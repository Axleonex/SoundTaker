"""Package a tested full Windows build. No tags or releases are created."""
import argparse
from hashlib import sha256
from pathlib import Path
import re
import subprocess
import sys
from tempfile import TemporaryDirectory
from zipfile import ZipFile, ZIP_DEFLATED

ROOT = Path(__file__).resolve().parents[1]
RELEASE = "https://github.com/Axleonex/SoundTaker/releases/download/"
COMMON = (
    "LICENSE", "THIRD_PARTY_NOTICES.md", "README.md", "SoundTaker Manual.html",
    "docs/MANUAL.md", "docs/DEVELOPMENT.md", "docs/app/NOTICE.txt",
    "licenses/LLVM-LICENSE.txt", "licenses/COPYING.MinGW-w64-runtime.txt",
    "licenses/COPYING.winpthreads.txt",
)
EDITOR = ("SoundTakerDesktop.exe", "soundtaker.exe")
LIVE = (
    "LV2/SoundTaker.lv2/SoundTaker.dll", "LV2/SoundTaker.lv2/soundtaker.ttl",
    "LV2/SoundTaker.lv2/manifest.ttl", "CLAP/SoundTaker.clap", "VST3/SoundTaker.vst3",
    "licenses/lv2-LICENSE.txt", "licenses/lv2-authors.txt", "licenses/clap-LICENSE.txt",
    "licenses/vst3-LICENSE.txt",
)
VAMP = ("vamp/soundtaker-vamp.dll", "vamp/VAMP-SDK-LICENSE.txt")
PACKS = {"Complete": EDITOR + LIVE + VAMP + ("Audacity/SoundTaker.ny",), "Standalone": EDITOR, "Live": LIVE, "Vamp": VAMP}
FFMPEG = (
    "ffmpeg.exe", "ffprobe.exe", "avcodec-63.dll", "avfilter-12.dll", "avformat-63.dll",
    "avutil-61.dll", "swresample-7.dll", "swscale-10.dll", "COPYING.LGPLv2.1",
    "BUILD.txt", "build-ffmpeg-windows.sh", "ffmpeg-9.1.tar.xz",
)


def media_files(directory):
    """Accept only the self-contained output of our trusted Windows build."""
    paths = {f"ffmpeg/{name}": directory / name for name in FFMPEG}
    for path in paths.values():
        if not path.is_file() or not path.stat().st_size:
            raise ValueError(f"Missing or empty FFmpeg file: {path}. See docs/DEVELOPMENT.md")
    for name, digest in (
        ("ffmpeg-9.1.tar.xz", "1a4d394ae63d190a526cd052eb4415c156b5c5e2df37efab41a7de0b8fde2433"),
        ("COPYING.LGPLv2.1", "246041b6ecf9bc32d718a62c57877c78b5eb397b6467e74ed7ae2626ab189c30"),
    ):
        if sha256((directory / name).read_bytes()).hexdigest() != digest:
            raise ValueError(f"Unexpected FFmpeg file: {name}")
    script = "build-ffmpeg-windows.sh"
    if (directory / script).read_bytes() != (ROOT / "tools" / script).read_bytes():
        raise ValueError("Rebuild FFmpeg with the current Windows build script")
    for program in ("ffmpeg", "ffprobe"):
        exe = directory / (program + ".exe")
        version = subprocess.check_output([exe, "-version"], timeout=15)
        license_text = subprocess.check_output([exe, "-hide_banner", "-L"], timeout=15)
        if (not version.startswith(f"{program} version 9.1 ".encode())
                or b"GNU Lesser General Public" not in license_text
                or b"version 2.1" not in license_text):
            raise ValueError(f"Expected LGPL 2.1+ FFmpeg 9.1: {exe}")
    signature = directory / "ffmpeg-9.1.tar.xz.asc"
    if signature.is_file():
        paths[f"ffmpeg/{signature.name}"] = signature
    return paths


def names_for(version):
    if not re.fullmatch(r"v\d+\.\d+\.\d+(?:-[a-z]+\.\d+)?", version):
        raise ValueError("Pass the full release tag, for example v0.1.0-beta.9")
    names = {kind: f"SoundTaker-{kind}-Windows-x64-{version}" for kind in PACKS}
    expected = {f"{RELEASE}{version}/{name}.zip" for name in names.values()}
    for doc in ("README.md", "docs/index.html"):
        text = (ROOT / doc).read_text(encoding="utf-8")
        actual = set(re.findall(re.escape(RELEASE) + r'[^"\s)]+\.zip', text))
        if actual != expected:
            raise ValueError(f"Check the release links in {doc}: {actual ^ expected}")
    return names


def package(build, output, version, media):
    names = names_for(version)
    output.mkdir(parents=True, exist_ok=True)
    sums = []
    with TemporaryDirectory(prefix="soundtaker-pack-") as temp:
        stage = Path(temp) / "install"
        subprocess.run([sys.executable, ROOT / "tools/render_manual.py", build], check=True)
        subprocess.run(["cmake", "--install", build, "--prefix", stage], check=True)
        paths = {path: stage / path for path in COMMON + PACKS["Complete"]}
        paths.update(media)
        images = sorted(p.relative_to(stage).as_posix() for p in (stage/"docs/images").iterdir()
                        if p.suffix in (".png", ".jpg"))
        paths.update({name: stage / name for name in images})
        for source in paths.values():
            if not source.is_file() or not source.stat().st_size:
                raise ValueError(f"Full build required. Missing or empty file: {source}")
        for kind, name in names.items():
            target = Path(temp) / (name + ".zip")
            files = [*COMMON, *images, *PACKS[kind]]
            if "SoundTakerDesktop.exe" in files:
                files.extend(media)
            with ZipFile(target, "w", ZIP_DEFLATED, compresslevel=9) as archive:
                for file in files:
                    archive.write(paths[file], name + "/" + file)
            with ZipFile(target) as archive:
                for file in files:
                    if archive.read(name + "/" + file) != paths[file].read_bytes():
                        raise ValueError(f"Archive mismatch: {file}")
            sums.append(f"{sha256(target.read_bytes()).hexdigest()}  {target.name}")
        analyzer = paths["Audacity/SoundTaker.ny"].read_bytes()
        (output / "SoundTaker.ny").write_bytes(analyzer)
        sums.append(f"{sha256(analyzer).hexdigest()}  SoundTaker.ny")
        for name in names.values():
            filename = name + ".zip"
            (output/filename).write_bytes((Path(temp)/filename).read_bytes())
    (output/"SHA256SUMS.txt").write_text("\n".join(sums)+"\n", encoding="ascii", newline="\n")
    print("\n".join(sums))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("build", type=Path)
    parser.add_argument("version")
    parser.add_argument("output", type=Path)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--ffmpeg-dir", type=Path, help="Trusted build-ffmpeg-windows.sh output (default: BUILD/ffmpeg)")
    mode.add_argument("--external-only", action="store_true", help="Omit FFmpeg from both editor packages")
    args = parser.parse_args()
    media = {} if args.external_only else media_files((args.ffmpeg_dir or args.build / "ffmpeg").resolve())
    package(args.build.resolve(), args.output.resolve(), args.version, media)
