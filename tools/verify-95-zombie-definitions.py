# SPDX-License-Identifier: AGPL-3.0-only
"""Compare 95 plant, projectile and zombie definitions with both retail baselines and this checkout."""
from typing import NamedTuple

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


class NativeDefinitions(NamedTuple):
    zombies: list
    plants: list
    damage: list
    allowed_levels: list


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
    plant_table, projectile_table = (0x31C9F0, 0x31C900) if label == "1073" else (0x29F2B0, 0x29F1C0)
    plants = []
    for index in range(53):
        kind, _, anim, card, cost, refresh, subclass, interval, _ = struct.unpack_from(
            "<9I", data, plant_table + index * 36)
        anim_id, resource, _ = struct.unpack_from("<3I", data, animations + 12 * anim)
        if kind != index or anim != anim_id:
            raise ValueError(f"{label}: invalid plant definition {index}")
        plants.append((name_at(resource).casefold(), card, cost, refresh, subclass, interval))

    damage = []
    for index in range(14):
        kind, image_row, value = struct.unpack_from("<3I", data, projectile_table + index * 12)
        if kind != index:
            raise ValueError(f"{label}: invalid projectile definition {index}")
        if image_row != 0:
            raise ValueError(f"{label}: projectile {index} uses unexpected image row {image_row}")
        damage.append(value)
    allowed_table = 0x320D98 if label == "1073" else 0x2A35B0
    allowed_levels = []
    row = struct.Struct("<51I")  # Zombie type followed by the 50 adventure levels.
    for index in range(33):
        kind, *flags = row.unpack_from(data, allowed_table + index * row.size)
        if kind != index or any(flag not in (0, 1) for flag in flags):
            raise ValueError(f"{label}: invalid adventure spawn row {index}")
        allowed_levels.append(flags)
    return NativeDefinitions(result, plants, damage, allowed_levels)


def reanimation_resources(root):
    config = (root / "assets/definitions/ResourceBuild.pvzbuild").read_text(encoding="utf-8")
    order = config.split("definition_order(reanim", 1)[1].split(")", 1)[0]
    return dict(re.findall(r"^\s*(REANIM_\w+):(\w+)", order, re.M))


def zombie_kinds(root):
    enums = (root / "pvzPerf/ConstEnums.h").read_text(encoding="utf-8")
    body = re.sub(r"/\*.*?\*/", "", enums, flags=re.S)
    body = body.split("enum ZombieType", 1)[1].split("NUM_ZOMBIE_TYPES", 1)[0]
    return re.findall(r"^\s*(ZOMBIE_\w+),", body, re.M)


def check_checkout(root, mod, goty):
    kinds = zombie_kinds(root)
    source = (root / "pvzPerf/Lawn/Zombie.cpp").read_text(encoding="utf-8")
    table = source.split("gZombieDefs[NUM_ZOMBIE_TYPES]", 1)[1].split("};", 1)[0]
    rows = re.findall(r"\{\s*(ZOMBIE_\w+),\s*(REANIM_\w+),\s*(\d+),\s*(\d+),\s*(\d+),\s*(\d+)\s*\}", table)
    resources = reanimation_resources(root)
    if len(rows) != len(goty):
        raise ValueError(f"checkout: found {len(rows)} definitions, expected {len(goty)}")
    for index, (kind, anim, *values) in enumerate(rows):
        _, retail_path, parameters, _ = goty[index]
        path = mod[index][1] if index < len(mod) else retail_path
        if kind != kinds[index] or tuple(map(int, values)) != parameters:
            raise ValueError(f"checkout: {kind} (slot {index}) differs in type or spawn parameters")
        resource = "reanim\\" + resources[anim] + ".reanim"
        if resource.casefold() != path.casefold():
            raise ValueError(f"checkout: {kind} uses {resource}, expected {path}")


def definition_rows(path, table):
    source = path.read_text(encoding="utf-8")
    body = source.split(table + "[", 1)[1].split("= {", 1)[1].split("};", 1)[0]
    body = re.sub(r"//[^\n]*", "", body)
    return [[field.strip() for field in row.split(",")] for row in re.findall(r"\{([^{}]*)\}", body)]


def enum_names(source, enum, end):
    body = source.split("enum " + enum + "\n{", 1)[1].split(end, 1)[0]
    names = []
    for field in re.sub(r"//[^\n]*", "", body).split(","):
        if field.strip():
            name, _, number = field.strip().partition("=")
            if number and int(number) != len(names):
                raise ValueError(f"{enum}: unexpected value for {name.strip()}")
            names.append(name.strip())
    return names


def check_plants_and_projectiles(root, samples):
    original, mod, goty = samples
    if original.plants != goty.plants or original.damage != goty.damage:
        raise ValueError("Retail plant or projectile definitions differ after resolving animation paths")
    lawn = root / "pvzPerf/Lawn"
    enums = (root / "pvzPerf/ConstEnums.h").read_text(encoding="utf-8")
    seeds = enum_names(enums, "SeedType", "NUM_SEED_TYPES")
    shots = enum_names(enums, "ProjectileType", "NUM_PROJECTILES")
    resources = reanimation_resources(root)
    classes = dict(re.findall(r"\b(SUBCLASS_\w+)\s*=\s*(\d+)", (lawn / "Plant.h").read_text(encoding="utf-8")))
    fields = ("animation", "card", "cost", "refresh", "subclass", "interval")
    rows = definition_rows(lawn / "Plant.cpp", "gPlantDefs")
    for name, row, expected, retail in zip(seeds, rows, mod.plants, original.plants, strict=True):
        seed, anim, card, cost, refresh, subclass, period = row
        if seed != "SeedType::" + name:
            raise ValueError(f"{name}: unexpected table entry {seed}")
        ticks, multiplier = period.split("*")
        interval_ns = int(ticks) * int(multiplier.strip().removesuffix("LL").replace("'", ""))
        path = "reanim\\" + resources[anim.removeprefix("ReanimationType::")] + ".reanim"
        subclass_id = int(classes[subclass.removeprefix("PlantSubClass::")])
        actual = (path.casefold(), int(card), int(cost), int(refresh), subclass_id, interval_ns)
        for field, value, want, baseline in zip(fields, actual, expected, retail, strict=True):
            expected_value = want * 10_000_000 if field == "interval" else want
            if value != expected_value:
                raise ValueError(f"{name} {field}: checkout {value}, expected {expected_value}")
            if want != baseline:
                print(f"{name} {field}: {baseline} -> {want}")
    rows = definition_rows(lawn / "Projectile.cpp", "gProjectileDefinition")
    for name, (kind, damage), want, baseline in zip(shots, rows, mod.damage, original.damage, strict=True):
        if kind != "ProjectileType::" + name or int(damage) != want:
            raise ValueError(f"{name}: checkout {kind} damage {damage}, expected {want}")
        if want != baseline:
            print(f"{name} damage: {baseline} -> {want}")
    print("Checkout: 53 plant definitions and 14 projectile damage values match 95. All native projectile image rows are zero.")


def check_adventure_levels(root, samples):
    retail, mod, goty = samples
    if retail.allowed_levels != goty.allowed_levels:
        raise ValueError("1051 and 1073 adventure spawn tables differ")

    source = (root / "pvzPerf/Lawn/Challenge.cpp").read_text(encoding="utf-8")
    body = source.split("gZombieAllowedLevels[NUM_ZOMBIE_TYPES]", 1)[1].split("};", 1)[0]
    body = re.sub(r"//[^\n]*", "", body)
    rows = re.findall(r"\{\s*(ZOMBIE_\w+)\s*,\s*\{([^{}]*)\}\s*\}", body)
    kinds = zombie_kinds(root)
    if len(rows) != len(kinds):
        raise ValueError(f"checkout: found {len(rows)} adventure spawn rows, expected {len(kinds)}")
    for index, (kind, values) in enumerate(rows):
        if kind != kinds[index]:
            raise ValueError(f"checkout: adventure spawn slot {index} is {kind}, expected {kinds[index]}")
        if index >= len(mod.allowed_levels):
            continue
        flags = [int(value.strip()) for value in values.split(",") if value.strip()]
        if len(flags) > 50:
            raise ValueError(f"checkout: too many adventure levels for {kind}")
        flags.extend([0] * (50 - len(flags)))  # C++ zero-initializes the remainder.
        for level, (actual, want, before) in enumerate(
                zip(flags, mod.allowed_levels[index], retail.allowed_levels[index], strict=True)):
            stage = f"{level // 10 + 1}-{level % 10 + 1}"
            if actual != want:
                raise ValueError(f"{kind} at {stage}: checkout {actual}, expected {want}")
            if want != before:
                print(f"{kind} at {stage}: {before} -> {want}")
    print("Checkout: all 1,650 shared adventure spawn flags match 95.")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for label, *_ in SAMPLES:
        parser.add_argument("exe_" + label, type=Path, metavar=label + ".exe")
    args = parser.parse_args()
    samples = [read_sample(getattr(args, "exe_" + s[0]), s) for s in SAMPLES]
    root = Path(__file__).resolve().parents[1]
    check_plants_and_projectiles(root, samples)
    check_adventure_levels(root, samples)
    original, mod, goty = [sample.zombies for sample in samples]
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
    check_checkout(root, mod, goty)
    print("Checkout: all 132 shared spawn parameters match 95.")


if __name__ == "__main__":
    main()
