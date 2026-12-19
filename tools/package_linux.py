"""Package a tested Linux x86-64 build without bundling system libraries."""
import argparse
from hashlib import sha256
from pathlib import Path
import platform
import subprocess
import tarfile
from tempfile import TemporaryDirectory

from package_windows import names_for, ROOT, RELEASE

REQUIRED = (
    "soundtaker", "CLAP/SoundTaker.clap", "LV2/SoundTaker.lv2/SoundTaker.so",
    "VST3/SoundTaker.vst3/Contents/x86_64-linux/SoundTaker.so", "vamp/soundtaker-vamp.so",
    "LV2/SoundTaker.lv2/manifest.ttl", "LV2/SoundTaker.lv2/soundtaker.ttl",
    "Audacity/SoundTaker.ny", "vamp/VAMP-SDK-LICENSE.txt", "licenses/lv2-LICENSE.txt",
    "licenses/lv2-authors.txt", "licenses/clap-LICENSE.txt", "licenses/vst3-LICENSE.txt",
    "LICENSE", "THIRD_PARTY_NOTICES.md", "docs/app/NOTICE.txt", "README.md", "docs/MANUAL.md", "docs/DEVELOPMENT.md",
)


def package(build, version, output):
    if platform.system() != "Linux" or platform.machine() != "x86_64":
        raise ValueError("Run on Linux x86-64")
    names_for(version)
    name = f"SoundTaker-Linux-x86_64-{version}"
    output.mkdir(parents=True, exist_ok=True)
    target = output / (name + ".tar.gz")
    for doc in ("README.md", "docs/index.html"):
        text = (ROOT / doc).read_text(encoding="utf-8")
        for asset in (target.name, "SoundTaker.ny"):
            if f"{RELEASE}{version}/{asset}" not in text:
                raise ValueError(f"Missing release URL for {asset} in {doc}")
    with TemporaryDirectory(prefix="soundtaker-linux-") as temp:
        stage = Path(temp) / name
        subprocess.run(["cmake", "--install", build, "--prefix", stage], check=True)
        images = sorted(p.relative_to(stage).as_posix() for p in (stage/"docs/images").iterdir()
                        if p.suffix in (".png", ".jpg"))
        files = [*REQUIRED, *images]
        for file in files:
            path = stage / file
            if path.is_symlink() or not path.is_file() or not path.stat().st_size:
                raise ValueError(f"Missing or invalid file: {file}")
            if file == "soundtaker" or file.endswith((".so", ".clap")):
                header = path.read_bytes()[:20]
                if header[:6] != b"\x7fELF\x02\x01" or header[18:20] != b"\x3e\x00":
                    raise ValueError(f"Expected Linux x86-64 binary: {file}")
        with tarfile.open(target, "w:gz") as archive:
            for file in files:
                item = archive.gettarinfo(stage/file, name + "/" + file)
                item.uid = item.gid = 0
                item.uname = item.gname = "root"
                item.mode = 0o755 if file == "soundtaker" else 0o644
                with (stage/file).open("rb") as stream:
                    archive.addfile(item, stream)
        with tarfile.open(target) as archive:
            for file in files:
                if archive.extractfile(name + "/" + file).read() != (stage/file).read_bytes():
                    raise ValueError(f"Archive mismatch: {file}")
        analyzer = (stage / "Audacity/SoundTaker.ny").read_bytes()
        (output / "SoundTaker.ny").write_bytes(analyzer)
    sums = [f"{sha256(path.read_bytes()).hexdigest()}  {path.name}"
            for path in (target, output / "SoundTaker.ny")]
    (output / "SHA256SUMS-linux.txt").write_text("\n".join(sums)+"\n", encoding="ascii")
    print("\n".join(sums))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("build", type=Path)
    parser.add_argument("version")
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    package(args.build.resolve(), args.version, args.output.resolve())
