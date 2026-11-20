# SPDX-License-Identifier: AGPL-3.0-only
"""Compare the localized 95 zombie definitions with its retail baselines and this checkout."""
import argparse
import hashlib
from pathlib import Path
import re
import struct


SAMPLES = (
    ("1051", "6f1729369ac9c5f859e8f3b55fe7d513fbc20b5c54127fd3a1c7e500237fde6f", 0x29DA80, 0x2A1340, 33),
    ("95", "85f6b14d5e02eacc8ed661a2952151a5f151809aa41599db2b659d1486d0252c", 0x29DA80, 0x2A1340, 33),
    ("1073", "5f650f52d12751e08b63e590edb0d9b9f09d087cea900baa0eb39e4af8eda251", 0x319B90, 0x31EA80, 34),
)


def read_sample(path, spec):
    label, digest, table, animations, count = spec
    data = path.read_bytes()
    if hashlib.sha256(data).hexdigest() != digest:
        raise ValueError(f"{label}: unexpected SHA-256 for {path}")

    pe, = struct.unpack_from("<I", data, 0x3C)
    sections, = struct.unpack_from("<H", data, pe + 6)
    optional_size, = struct.unpack_from("<H", data, pe + 20)
    base, = struct.unpack_from("<I", data, pe + 24 + 28)
    section_table = pe + 24 + optional_size
    mappings = [struct.unpack_from("<III", data, section_table + 40 * i + 12)
                for i in range(sections)]

    def name_at(address):
        rva = address - base
        for start, size, raw in mappings:
            if start <= rva < start + size:
                offset = raw + rva - start
                return data[offset:data.index(b"\0", offset)].decode("ascii")
        raise ValueError(f"{label}: unmapped string at {address:#x}")

    result = []
    for index in range(count):
        kind, anim, *values, name = struct.unpack_from("<7I", data, table + 28 * index)
        anim_id, resource, _ = struct.unpack_from("<3I", data, animations + 12 * anim)
        if kind != index or anim_id != anim:
            raise ValueError(f"{label}: invalid table entry {index}")
        result.append((anim, name_at(resource), tuple(values), name_at(name)))
    return result


def check_checkout(root, mod, goty):
    enums = (root / "pvzPerf/ConstEnums.h").read_text(encoding="utf-8")
    enum_body = re.search(r"enum ZombieType\s*\{([^}]+)\}", enums).group(1)
    kinds = re.findall(r"^\s*(ZOMBIE_\w+),", enum_body, re.M)
    source = (root / "pvzPerf/Lawn/Zombie.cpp").read_text(encoding="utf-8")
    table = source.split("gZombieDefs[NUM_ZOMBIE_TYPES]", 1)[1].split("};", 1)[0]
    rows = re.findall(r"\{\s*(ZOMBIE_\w+),\s*(REANIM_\w+),\s*(\d+),\s*(\d+),\s*(\d+),\s*(\d+)\s*\}", table)
    config = (root / "assets/definitions/ResourceBuild.pvzbuild").read_text(encoding="utf-8")
    order = config.split("definition_order(reanim", 1)[1].split(")", 1)[0]
    resources = dict(re.findall(r"^\s*(REANIM_\w+):(\w+)", order, re.M))
    if len(rows) != len(goty):
        raise ValueError(f"checkout: found {len(rows)} definitions, expected {len(goty)}")
    for index, (kind, anim, *values) in enumerate(rows):
        _, retail_path, parameters, _ = goty[index]
        path = mod[index][1] if index < len(mod) else retail_path
        if kind != kinds[index] or tuple(map(int, values)) != parameters:
            raise ValueError(f"checkout: {kind} (slot {index}) differs in type or spawn parameters")
        resource = "reanim\\" + resources[anim] + ".reanim"
        if resource.casefold() != path.casefold():
            if resource.casefold() != retail_path.casefold():
                raise ValueError(f"checkout: {kind} uses unexpected resource {resource}")
            print(f"checkout: {kind} still uses the 1073 resource {resource}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for label, *_ in SAMPLES:
        parser.add_argument("exe_" + label, type=Path, metavar=label + ".exe")
    args = parser.parse_args()
    original, mod, goty = [read_sample(getattr(args, "exe_" + s[0]), s) for s in SAMPLES]
    if original != mod:
        raise ValueError("95 and 1051 zombie definitions differ")
    changed_paths = []
    renumbered = 0
    for index, (before, after) in enumerate(zip(original, goty)):
        if before[2:] != after[2:]:
            raise ValueError(f"retail slot {index}: different spawn parameters or name")
        renumbered += before[0] != after[0]
        if before[1] != after[1]:
            changed_paths.append(index)
            print(f"slot {index}: {before[1]} ({before[0]}) -> {after[1]} ({after[0]})")
    print(f"{len(original)} common types, {renumbered} changed animation IDs, {len(changed_paths)} changed resource paths")
    print(f"1073 slot 33: {goty[33][3]}")
    check_checkout(Path(__file__).resolve().parents[1], mod, goty)
    print("Checkout: all 132 shared spawn parameters match 95.")


if __name__ == "__main__":
    main()
