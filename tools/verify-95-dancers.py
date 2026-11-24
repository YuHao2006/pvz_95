# SPDX-License-Identifier: AGPL-3.0-only
"""Verify the 95 dancer animation sources against a separately supplied original main.pak."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import struct
import zlib


PAK_SHA256 = "3b5291c6600076aaf1791ae1fb2dbf247290a23e903d1d376413da17358e049d"
DANCERS = {"REANIM_DANCER": "Zombie_Jackson", "REANIM_BACKUP_DANCER": "Zombie_dancer"}
FIELDS = ("x", "y", "skew-x", "skew-y", "scale-x", "scale-y", "cel", "alpha")
TRANSFORM = struct.Struct("<8f")


def archive_entries(path):
    encoded = path.read_bytes()
    if hashlib.sha256(encoded).hexdigest() != PAK_SHA256:
        raise ValueError("Expected the documented 95 main.pak (SHA-256 mismatch)")
    data = encoded.translate(bytes(v ^ 0xF7 for v in range(256)))
    entries = []
    pos = 8
    while not data[pos] & 0x80:
        length = data[pos + 1]
        name = data[pos + 2:pos + 2 + length].decode("latin1").replace("\\", "/")
        size, = struct.unpack_from("<I", data, pos + 2 + length)
        entries.append((name.lower(), size))
        pos += length + 14
    pos += 1
    result = {}
    view = memoryview(data)
    for name, size in entries:
        result[name] = view[pos:pos + size]
        pos += size
    return result


def read_string(raw, pos):
    size, = struct.unpack_from("<I", raw, pos)
    start = pos + 4
    return raw[start:start + size].decode("ascii"), start + size


def check_animation(name, source, packed):
    raw = zlib.decompress(packed[8:])
    track_count, fps = struct.unpack_from("<If", raw, 8)
    tracks = source.split("    Track {")
    header = tracks.pop(0)
    if not re.search(r"export component " + re.escape(name) + r"\s*\{", header):
        raise ValueError(f"{name}: unexpected component name")
    if float(re.search(r"fps:\s*([\d.]+);", header)[1]) != fps or len(tracks) != track_count:
        raise ValueError(f"{name}: track count or frame rate differs")

    images = set()
    frames = 0
    pos = 24 + 12 * track_count
    for index, track in enumerate(tracks):
        track_name, pos = read_string(raw, pos)
        stride, = struct.unpack_from("<I", raw, pos)
        count, = struct.unpack_from("<I", raw, 24 + 12 * index + 8)
        if (stride != 44 or track_name != re.search(r'source-name:\s*"([^"]+)";', track)[1]
                or count != int(re.search(r"frame-count:\s*(\d+);", track)[1])):
            raise ValueError(f"{name} track {index}: expected {track_name} with {count} frames")
        transforms = pos + 4
        pos = transforms + stride * count
        numbers = dict.fromkeys(FIELDS, -10000.0)
        image = ""
        keys = {}
        for frame, body in re.findall(r"\bframe\s+(\d+)\s*\{([^}]*)\}", track):
            frame = int(frame)
            if frame in keys or frame >= count:
                raise ValueError(f"{name}/{track_name}: invalid key at {frame}")
            keys[frame] = body
        for frame in range(count):
            for token in keys.get(frame, "").split(";"):
                if not token.strip():
                    continue
                field, value = (s.strip() for s in token.split(":", 1))
                if field == "image":
                    image = "" if value == "none" else value
                elif field in numbers:
                    numbers[field] = float(value)
                else:
                    raise ValueError(f"{name}/{track_name}: unexpected field {field}")
            offset = transforms + stride * frame
            if TRANSFORM.pack(*numbers.values()) != raw[offset:offset + TRANSFORM.size]:
                raise ValueError(f"{name}/{track_name} frame {frame}: transform differs")
            for expected in (image, "", ""):  # The dancer tracks have no fonts or text.
                actual, pos = read_string(raw, pos)
                if actual != expected:
                    raise ValueError(f"{name}/{track_name} frame {frame}: {expected!r} differs from {actual!r}")
            if image:
                images.add("reanim/" + image.removeprefix("IMAGE_REANIM_").lower() + ".png")
        frames += count
    if pos != len(raw):
        raise ValueError(f"{name}: unread compiled animation data")
    print(f"{name}: {track_count} tracks, {frames} track frames, {fps:g} fps")
    return images


def check_artwork(root, entries, names):
    from io import BytesIO
    from PIL import Image
    manifest = root / "assets/definitions/dancer-source-crops.json"
    crops = json.loads(manifest.read_bytes())["images"] if manifest.exists() else {}
    crops = {key.lower(): value for key, value in crops.items()}
    for folder in ("particles", "reanim"):
        local = {p.name.lower(): p for p in (root / "assets/runtime" / folder).iterdir()}
        for name in sorted(n for n in names if n.startswith(folder + "/")):
            path = local[name.split("/")[1]]
            if path.read_bytes() != entries[name]:
                record = crops.get("runtime/" + name)
                if record and record["originalSha256"] == hashlib.sha256(entries[name]).hexdigest():
                    with Image.open(path) as actual, Image.open(BytesIO(entries[name])) as expected:
                        if actual.size == expected.size and actual.convert("RGBA").convert("RGBa").tobytes() == expected.convert("RGBA").convert("RGBa").tobytes():
                            continue
                raise ValueError(f"{name}: original PNG differs from 95")
    print(f"{len(names)} original sprites match the supplied PAK in size and visible pixels")
    hd = root / "assets/high-resolution"
    if hd.is_dir():
        bindings = json.loads((hd / "images.json").read_bytes())["images"]
        approved = json.loads((hd / "package4x-validation.json").read_bytes())["dancer95Review"]["images"]
        dancer_images = names - {"reanim/zombie_jaw.png"}  # Shared jaw has its own HD binding.
        paths = {bindings[name] for name in dancer_images}
        if paths != set(approved):
            raise ValueError("HD dancer bindings differ from the reviewed artwork set")
        for path, digest in approved.items():
            if hashlib.sha256((hd / path).read_bytes()).hexdigest() != digest:
                record = crops.get("high-resolution/" + path.lower())
                if record and record["originalSha256"] == digest:
                    with Image.open(hd / path) as image:
                        if list(image.size) == record["canvas"] and hashlib.sha256(image.convert("RGBA").tobytes()).hexdigest() == record["rgbaSha256"]:
                            continue
                raise ValueError(f"{path}: HD PNG differs from the approved export")
        print(f"{len(paths)} reviewed HD PNGs match the active bindings")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("pak", type=Path)
    parser.add_argument("--artwork", action="store_true", help="also check locally installed PNG files")
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[1]
    definitions = root / "assets/definitions"
    entries = archive_entries(args.pak)
    config = (definitions / "ResourceBuild.pvzbuild").read_text(encoding="utf-8")
    order = config.split("definition_order(reanim", 1)[1].split(")", 1)[0]
    resources = dict(re.findall(r"^\s*(REANIM_\w+):(\w+)", order, re.M))
    manifest = json.loads((definitions / "resources.json").read_bytes())["manifest"]
    head_paths = {entry["attrs"]["id"]: entry["attrs"]["path"]
                  for group in manifest["children"] for entry in group["children"]
                  if entry["tag"] == "Image" and "id" in entry["attrs"]}
    for key, expected in (("ZOMBIEDANCERHEAD", "ZombieDancerHead"),
                          ("ZOMBIEBACKUPDANCERHEAD", "ZombieBackupDancerHead")):
        if head_paths.get(key) != expected:
            raise ValueError(f"{key}: expected detached head image {expected}")
    images = {"particles/zombiedancerhead.png", "particles/zombiebackupdancerhead.png",
              "reanim/zombie_jackson_outerarm_upper2.png"}
    for slot, name in DANCERS.items():
        if resources[slot] != name:
            raise ValueError(f"{slot}: expected {name}, got {resources[slot]}")
        source = (definitions / "reanim/units" / (name + ".dsl")).read_text(encoding="utf-8")
        images.update(check_animation(name, source, entries["compiled/reanim/" + name.lower() + ".reanim.compiled"]))
    if args.artwork:
        check_artwork(root, entries, images)


if __name__ == "__main__":
    main()
