#!/usr/bin/env python3
"""Assemble the 95 desktop runtime variants behind one renderer-probing launcher."""

import argparse
from pathlib import Path
import shutil
import tarfile
import tempfile
import zipfile


ROOT = Path(__file__).resolve().parents[1]
RENDERERS = ("vulkan13", "vulkan10")


def assignments(values, parser):
    result = {}
    for value in values:
        name, separator, directory = value.partition("=")
        if not separator or not directory or name in result:
            parser.error(f"Invalid or repeated directory assignment: {value}")
        result[name] = Path(directory)
    return result


def copy(source, destination, executable=False):
    destination.parent.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(source, destination)
    destination.chmod(0o755 if executable else 0o644)


def package(args, engines, libraries):
    windows = args.platform == "windows"
    launcher = "play.cmd" if windows else "play.sh"
    binary = "pvz_perf.exe" if windows else "pvz_perf"
    converter = "pvz_dat64_converter.exe" if windows else "pvz_dat64_converter"
    args.output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="pvz95-combined-", dir=args.output.parent) as temp:
        work = Path(temp)
        stage = work / "contents"
        copy(ROOT / "tools/release-launchers" / launcher, stage / launcher, True)
        copy(ROOT / "LICENSE", stage / "LICENSE")
        copy(ROOT / "pvzPerf/SexyAppFramework/PopCap Framework License.txt",
             stage / "licenses/PopCap-Framework.txt")
        if args.pak:
            copy(args.pak, stage / "main.pak64")

        for arch, source in libraries.items():
            folder = stage / ("dll" if windows else "lib") / arch
            required = ("bass.dll", "pvz_dfu.dll") if windows else ("libbass.so",)
            optional = () if windows else ("libopenal.so.1", "libgcc_s.so.1", "libstdc++.so.6")
            for name in required + tuple(name for name in optional if (source / name).is_file()):
                copy(source / name, folder / name)

        for variant, source in engines.items():
            destination = stage / "bin" / variant
            copy(source / binary, destination / binary, True)
            copy(source / "data" / converter, destination / "data" / converter, True)
            backend = variant.split("/")[1]
            if backend in RENDERERS:
                shaders = list((source / "shaders").rglob("*.spv"))
                if not shaders:
                    raise ValueError(f"No Vulkan shaders in {source}")
                for shader in shaders:
                    copy(shader, destination / shader.relative_to(source))
            for effect in (source / "effects").rglob("*"):
                if effect.is_file() and effect.suffix.lower() in {".hlsl", ".hlsli", ".dds", ".txt"}:
                    copy(effect, destination / effect.relative_to(source))

        built = work / "archive"
        if args.output.suffix == ".zip":
            with zipfile.ZipFile(built, "w", zipfile.ZIP_DEFLATED, compresslevel=4) as archive:
                for path in sorted(stage.rglob("*")):
                    if path.is_file():
                        archive.write(path, path.relative_to(stage).as_posix())
        elif args.output.name.endswith(".tar.gz"):
            with tarfile.open(built, "w:gz", compresslevel=4) as archive:
                for path in sorted(stage.rglob("*")):
                    name = path.relative_to(stage).as_posix()
                    info = archive.gettarinfo(str(path), name)
                    executable = path.name in {launcher, binary, converter}
                    info.mode = 0o755 if path.is_dir() or executable else 0o644
                    if info.isfile():
                        with path.open("rb") as source:
                            archive.addfile(info, source)
                    else:
                        archive.addfile(info)
        else:
            built = stage
        built.rename(args.output)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("platform", choices=("windows", "linux"))
    parser.add_argument("output", type=Path, help="new directory, .zip, or .tar.gz")
    parser.add_argument("--engine", action="append", required=True, metavar="ARCH/BACKEND=DIR")
    parser.add_argument("--libraries", action="append", required=True, metavar="ARCH=DIR")
    parser.add_argument("--pak", type=Path, help="include this resource file as main.pak64")
    args = parser.parse_args()
    engines = assignments(args.engine, parser)
    libraries = assignments(args.libraries, parser)
    if libraries.keys() - {"x64", "arm64"}:
        parser.error("Supported architectures are x64 and arm64")
    required = {f"{arch}/{backend}" for arch in libraries for backend in RENDERERS}
    optional = {f"{arch}/opengl" for arch in libraries} if args.platform == "windows" else set()
    if required - engines.keys() or engines.keys() - (required | optional):
        parser.error("Supply Vulkan 1.3 and 1.0 for each architecture, with optional Windows OpenGL")
    if args.output.exists():
        parser.error(f"Output already exists: {args.output}")
    package(args, engines, libraries)


if __name__ == "__main__":
    main()
