# SPDX-License-Identifier: AGPL-3.0-only
"""Audit the packaged 1051/95 x86 executables without running them (requires Capstone)."""
import argparse
from collections import Counter
import hashlib
from pathlib import Path
import re
import struct

import capstone
from capstone.x86_const import X86_OP_IMM


def read_sample(path, digest):
    data = path.read_bytes()
    if hashlib.sha256(data).hexdigest() != digest:
        raise ValueError(f"unexpected sample SHA-256: {path}")
    return data


def audit_data_fields(changed):
    # Raw file offsets in the hash-checked 1051 and 95 executables.
    tables = (
        ("plant price", 0x29F2B0 + 16, 53, 36),
        ("plant recharge", 0x29F2B0 + 20, 53, 36),
        ("plant action cycle", 0x29F2B0 + 28, 53, 36),
        ("projectile damage", 0x29F1C0 + 8, 14, 12),
        ("adventure eligibility", 0x2A35B0, 33 * 50, 4),
    )
    remaining = changed.copy()
    for name, first, count, stride in tables:
        fields = byte_count = 0
        for offset in range(first, first + count * stride, stride):
            matched = remaining.intersection(range(offset, offset + 4))
            if matched:
                fields += 1
                byte_count += len(matched)
                remaining.difference_update(matched)
        print(f"  {name}: {fields} changed fields, {byte_count} changed bytes")
    if remaining:
        raise ValueError(f"unclassified .data bytes at {sorted(map(hex, remaining))}")


def inspect(retail, mod, show_sites):
    pe, = struct.unpack_from("<I", mod, 0x3C)
    optional = pe + 24
    count, = struct.unpack_from("<H", mod, pe + 6)
    optional_size, = struct.unpack_from("<H", mod, pe + 20)
    base, = struct.unpack_from("<I", mod, optional + 28)
    header_end, = struct.unpack_from("<I", mod, optional + 60)
    table = optional + optional_size
    padding = table + count * 40
    regions = [("headers", padding, header_end)]
    for i in range(count):
        name, size, rva, raw_size, raw = struct.unpack_from("<8sIIII", mod, table + i * 40)
        name = name.rstrip(b"\0").decode("ascii")
        regions.append((name, raw, raw + raw_size))
        if name == ".text":
            code_raw, code_rva, code_size = raw, rva, min(size, raw_size)

    changed = {i for i, (a, b) in enumerate(zip(retail, mod, strict=True)) if a != b}
    counts = {name: sum(lo <= i < hi for i in changed) for name, lo, hi in regions}
    if counts != {"headers": 1813, ".text": 872, ".rdata": 33, ".data": 36, ".rsrc": 0} or sum(counts.values()) != len(changed):
        raise ValueError(f"unexpected file differences: {counts}")
    print(f"{len(changed)} changed file bytes: {counts}")

    for name, lo, hi in regions:
        if name == ".data":
            audit_data_fields({i for i in changed if lo <= i < hi})

    # Check every candidate start, including adjacent/overlapping rel32 encodings.
    decoder = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32)
    decoder.detail = True
    sites = []
    for match in re.finditer(rb"(?=([\xe8\xe9]|\x0f[\x80-\x8f]))", mod[code_raw:code_raw + code_size]):
        raw = code_raw + match.start()
        end = raw + len(match[1]) + 4
        target = code_rva + end - code_raw + struct.unpack_from("<i", mod, end - 4)[0]
        if padding <= target < header_end and mod[raw:end] != retail[raw:end]:
            ins = next(decoder.disasm(mod[raw:end], base + code_rva + raw - code_raw, count=1))
            sites.append((ins.address, ins.mnemonic, target))
    entries = {target for _, _, target in sites}
    if len(sites) != 67 or len(entries) != 53:
        raise ValueError(f"unexpected direct branch counts: {len(sites)} sites, {len(entries)} entries")
    print(f"{len(sites)} direct transfers to {len(entries)} header entries: {dict(Counter(op for _, op, _ in sites))}")
    if show_sites:
        for address, op, target in sites:
            print(f"  {address:#010x}  {op:<5}  {base + target:#010x}")

    pending = list(entries)
    decoded = set()
    covered = set()
    while pending:
        rva = pending.pop()
        if rva in decoded or not padding <= rva < header_end:
            continue
        ins = next(decoder.disasm(mod[rva:min(rva + 15, header_end)], base + rva, count=1), None)
        if ins is None:
            raise ValueError(f"cannot decode header instruction at RVA {rva:#x}")
        span = range(rva, rva + ins.size)
        if not covered.isdisjoint(span):
            raise ValueError(f"overlapping instructions at RVA {rva:#x}")
        decoded.add(rva)
        covered.update(span)
        if ins.group(capstone.CS_GRP_JUMP) or ins.group(capstone.CS_GRP_CALL):
            if ins.operands[0].type == X86_OP_IMM:
                pending.append(ins.operands[0].imm - base)
        if not ins.group(capstone.CS_GRP_RET) and ins.mnemonic not in ("jmp", "int3"):
            pending.append(rva + ins.size)

    header_changes = {i for i in changed if padding <= i < header_end}
    outside = header_changes - covered
    filler = {i for i in outside if mod[i] in (0x90, 0xCC)}
    if (len(decoded), len(covered), len(header_changes & covered)) != (537, 2331, 1803):
        raise ValueError("unexpected reachable header-code coverage")
    if (any(retail[i] for i in covered) or Counter(mod[i] for i in filler) != {0x90: 6, 0xCC: 2}
            or outside - filler != {0x9C0, 0x9C1} or struct.unpack_from("<d", mod, 0x9BA)[0] != 2.5):
        raise ValueError("unexpected header padding or constant")
    print("537 reachable instructions occupy 2331 bytes of original zero padding; 1803 of those bytes changed.")
    print("Other changed header bytes: 6 NOP, 2 INT3, 2 bytes of the double 2.5 at RVA 0x9BA.")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("retail_1051", type=Path)
    parser.add_argument("mod_95", type=Path)
    parser.add_argument("--sites", action="store_true", help="list source and destination virtual addresses")
    args = parser.parse_args()
    inspect(read_sample(args.retail_1051, "6f1729369ac9c5f859e8f3b55fe7d513fbc20b5c54127fd3a1c7e500237fde6f"),
            read_sample(args.mod_95, "85f6b14d5e02eacc8ed661a2952151a5f151809aa41599db2b659d1486d0252c"),
            args.sites)
