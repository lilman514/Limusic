#!/usr/bin/env python3
"""Deploy a native MSVC build and archive its runtime."""

import argparse
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
from zipfile import ZIP_DEFLATED, ZipFile

from windows_qt_runtime import validate_qt_runtime


def require(path: Path) -> Path:
    if not path.exists():
        raise SystemExit(f"Missing package input: {path}")
    return path


def copy_msvc_runtime(stage: Path) -> None:
    redist = os.environ.get("VCToolsRedistDir")
    if not redist:
        raise SystemExit("VCToolsRedistDir is missing; run from an MSVC developer shell")
    directories = [path for path in Path(redist).glob("x64/Microsoft.VC*.CRT") if path.is_dir()]
    if len(directories) != 1:
        raise SystemExit(f"Expected one x64 MSVC CRT directory under {redist}")
    runtime = directories[0]
    for name in ("msvcp140.dll", "vcruntime140.dll", "vcruntime140_1.dll"):
        require(runtime / name)
    for path in runtime.glob("*.dll"):
        shutil.copy2(path, stage / path.name)


def write_rust_notices(source: Path, target: Path) -> None:
    metadata = json.loads(subprocess.check_output(
        ["cargo", "metadata", "--format-version=1", "--locked", "--offline",
         "--filter-platform", "x86_64-pc-windows-msvc"], cwd=source))
    with target.open("w", encoding="utf-8") as out:
        for crate in metadata["packages"]:
            if not crate["source"]:
                continue
            name, version = crate["name"], crate["version"]
            base = Path(crate["manifest_path"]).parent
            out.write(f"{name} {version}  ({crate['license']})\nhttps://crates.io/crates/{name}/{version}\n\n")
            files = [f for f in base.iterdir() if f.is_file() and
                     f.name.lower().startswith(("license", "copying", "notice", "copyright"))]
            if name == "signalsmith-stretch":
                files.extend(base / dep / "LICENSE.txt" for dep in ("signalsmith-linear", "signalsmith-stretch"))
            if not files:
                # The dasp crates declare dual licensing but ship no separate license files.
                if crate["license"] != "MIT OR Apache-2.0":
                    raise SystemExit(f"Missing license for {name} {version}")
                out.write("Distributed under Apache-2.0. See LiteRT-LICENSE.txt for the full license.\n\n")
            for file in sorted(files):
                out.write(file.relative_to(base).as_posix() + "\n")
                out.write(file.read_text(encoding="utf-8") + "\n\n")


def copy_notices(source: Path, build: Path, qt: Path, stage: Path, discord: bool) -> None:
    licenses = stage / "licenses"
    licenses.mkdir(exist_ok=True)
    for name in ("LICENSE", "THIRD_PARTY_NOTICES.md"):
        shutil.copy2(require(source / name), stage / name)
    notices = {
        "WebView2-LICENSE.txt": "vendor/webview2/LICENSE.txt",
        "LiteRT-LICENSE.txt": "vendor/litert/LICENSE",
        "ChromiumCdm-LICENSE.txt": "third_party/chromium_cdm/LICENSE",
        "models/slop/LICENSE": "app/src/playback/slop_model/LICENSE",
        "licenses/GPL-3.0.txt": "third_party/ffmpeg/COPYING.GPLv3",
        "licenses/LGPL-3.0.txt": "third_party/ffmpeg/COPYING.LGPLv3",
        "licenses/LGPL-2.1.txt": "third_party/ffmpeg/COPYING.LGPLv2.1",
        "licenses/SpaceGrotesk.txt": "app/qml/assets/fonts/SpaceGrotesk-LICENSE.txt",
        "licenses/Inter.txt": "app/qml/assets/fonts/Inter-LICENSE.txt",
    }
    if discord:
        notices["DiscordSocialSdk-Notices.txt"] = "vendor/discord_social_sdk/License-Notices.txt"
    for target, origin in notices.items():
        shutil.copy2(require(source / origin), stage / target)
    shutil.copy2(require(build / "youtube-po-minter-licenses.txt"), licenses)
    write_rust_notices(source, licenses / "Rust-Dependencies.txt")
    ffmpeg = os.environ.get("LIMUSIC_FFMPEG_DIR")
    if ffmpeg:
        shutil.copy2(require(Path(ffmpeg) / "README.txt"), licenses / "FFmpeg-Build.txt")
    qt_notices = require(source / "licenses/qt-6.12.0")
    (licenses / qt_notices.name).mkdir(exist_ok=True)
    for notice in qt_notices.glob("*.txt"):
        shutil.copy2(notice, licenses / qt_notices.name)
    for module in ("qtbase", "qtdeclarative", "qtmultimedia", "qtsvg", "qttranslations", "qtwebsockets"):
        for manifest in (qt / "sbom").glob(module + "-*.spdx"):
            if not manifest.name.endswith(".source.spdx"):
                shutil.copy2(manifest, licenses)


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--build-dir", type=Path, required=True)
    parser.add_argument("--qt-root", type=Path, required=True)
    parser.add_argument("--discord", action="store_true", help="Include the optional Discord Social SDK integration")
    output = parser.add_mutually_exclusive_group(required=True)
    output.add_argument("--output", type=Path)
    output.add_argument("--local", nargs="?", type=Path, metavar="DIR",
                        const=Path(__file__).resolve().parents[1] / "build" / "Limusic",
                        help="Stage a local player without archiving, optionally in a separate test folder")
    args = parser.parse_args()

    build = args.build_dir.resolve()
    qt = args.qt_root.resolve()
    package = args.output.resolve() if args.output else None
    source = Path(__file__).resolve().parent.parent
    if package:
        package.parent.mkdir(parents=True, exist_ok=True)
        temp_stage = tempfile.TemporaryDirectory(dir=package.parent)
    stage = args.local.resolve() if args.local else Path(temp_stage.name) / "Limusic"
    stage.mkdir(parents=True, exist_ok=True)

    binaries = ("Limusic.exe", "orchard-auth-helper.exe", "orchard-widevine-host.exe", "WebView2Loader.dll",
                "limusic-mix-preview.exe", "libLiteRt.dll", "ffmpeg.exe", "ffprobe.exe", "ffmpeg-LICENSE.txt")
    if args.discord:
        binaries += ("discord_partner_sdk.dll", "orchard-discord.dll")
    for name in binaries:
        shutil.copy2(require(build / name), stage / name)
    detector = Path("models/slop/fakeprint_lr.f32")
    (stage / detector.parent).mkdir(parents=True, exist_ok=True)
    shutil.copy2(require(source / detector), stage / detector)
    copy_notices(source, build, qt, stage, args.discord)
    # The updater launches app-local CRT DLLs without running a system installer.
    if not args.local:
        copy_msvc_runtime(stage)

    deploy = require(qt / "bin" / "windeployqt.exe")
    # Qt Quick uses Direct3D 11 and Windows' WARP software renderer.
    runtime = ["--no-system-d3d-compiler", "--no-system-dxc-compiler", "--no-opengl-sw"] if package else []
    for exe in ("Limusic.exe", "orchard-auth-helper.exe"):
        subprocess.run([str(deploy), "--release", "--no-compiler-runtime", *runtime, "--qmldir",
                        str(source / "app" / "qml"), "--dir", str(stage),
                        str(stage / exe)], check=True)
    (stage / "sqldrivers").mkdir(exist_ok=True)
    shutil.copy2(require(qt / "plugins" / "sqldrivers" / "qsqlite.dll"),
                 stage / "sqldrivers" / "qsqlite.dll")

    required = ("platforms/qwindows.dll", "multimedia/ffmpegmediaplugin.dll", "models/slop/fakeprint_lr.f32")
    for name in required:
        require(stage / name)
    # Supported Windows versions supply ICU. Never ship DLLs copied from System32.
    if package:
        for name in ("icu.dll", "icuuc.dll", "icuin.dll"):
            if (stage / name).exists():
                raise SystemExit(f"Unexpected Windows system library in package: {name}")
    # Sign-in uses the system WebView2 runtime; a bundled Chromium means a stray QML import.
    for name in ("Qt6WebEngineCore.dll", "Qt6WebView.dll", "QtWebEngineProcess.exe"):
        if (stage / name).exists():
            raise SystemExit(f"Unexpected Qt web runtime in package: {name}")
    validate_qt_runtime(stage)
    if args.local:
        print(stage / "Limusic.exe")
        return

    package.parent.mkdir(parents=True, exist_ok=True)
    if package.suffix.lower() == ".zip":
        with tempfile.TemporaryDirectory(dir=package.parent) as temp:
            archive = Path(temp) / package.name
            with ZipFile(archive, "w", ZIP_DEFLATED, compresslevel=3) as output:
                for file in sorted(stage.rglob("*")):
                    if file.is_file():
                        output.write(file, file.relative_to(stage).as_posix())
            archive.replace(package)
        print(package)
        return
    if package.exists():
        package.unlink()
    seven_zip = (shutil.which("7z") or shutil.which("7z.exe") or
                 str(Path("C:/Program Files/7-Zip/7z.exe")))
    if not Path(seven_zip).exists():
        raise SystemExit("7z is required to create the Windows archive")
    # Solid LZMA2 keeps FFmpeg and the models from eating the whole release shelf.
    subprocess.run([seven_zip, "a", "-t7z", "-m0=lzma2", "-mx=9", "-ms=on",
                    str(package), stage.name], cwd=stage.parent, check=True)
    subprocess.run([seven_zip, "t", str(package)], check=True)
    print(package)


if __name__ == "__main__":
    main()
