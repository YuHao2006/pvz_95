"""Verify that a packaged 95 edition retains the flag zombie but no Zombatar resources."""
import argparse
import json
from pathlib import Path
import zipfile


def check(names):
    for name in names:
        if any(term in name.lower() for term in ("zombatar", "woodsign3")):
            raise ValueError(f"Unexpected avatar resource: {name}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("pak", type=Path)
    parser.add_argument("manifest", type=Path)
    args = parser.parse_args()
    manifest = json.loads(args.manifest.read_bytes())
    definitions = manifest["definition_atlases"]
    for required in ("zombie", "zombie_flagpole", "selectorscreen"):
        if f"compiled/reanim/{required}.compiled" not in definitions:
            raise ValueError(f"Missing 95 animation: {required}")
    for atlases in (definitions, manifest["scene_atlases"]):
        check(atlases)
        for atlas in atlases.values():
            check(atlas.get("source_files", []))
    with zipfile.ZipFile(args.pak) as archive:
        check(archive.namelist())
        for path in archive.namelist():
            if not path.lower().endswith((".compiled", ".txt", ".json")):
                continue
            data = archive.read(path).lower()
            for word in ("zombatar", "woodsign3"):
                if any(word.encode(enc) in data for enc in ("ascii", "utf-16le")):
                    raise ValueError(f"Avatar reference inside {path}: {word}")
    print(f"Verified {args.pak.name}: flag zombie retained; avatar entries and atlas inputs absent.")


if __name__ == "__main__":
    main()
