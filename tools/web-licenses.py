"""Assemble browser runtime notices from the upstream WASI SDK 35 revisions."""
from pathlib import Path
from urllib.request import urlopen

root = Path(__file__).resolve().parents[1]
sources = {
    "llvm/llvm-project/5b10d2d74929eae78912771222c9855af97496f4": [
        f"{component}/LICENSE.TXT" for component in
        ("llvm", "libcxx", "libcxxabi", "compiler-rt", "libunwind")
    ],
    "WebAssembly/wasi-libc/1b72a152edb329d7b8400d03d5db85ede3dd13ac": [
        "LICENSE", "LICENSE-APACHE-LLVM", "LICENSE-APACHE", "LICENSE-MIT",
        "libc-bottom-half/cloudlibc/LICENSE", "libc-top-half/musl/COPYRIGHT",
        "fts/musl-fts/COPYING", "dlmalloc/src/malloc.c"
    ]
}
parts = ["SoundTaker", (root / "LICENSE").read_text(encoding="utf8"),
         "WebAssembly runtime notices (WASI SDK 35). Some files cover the broader toolchain."]
for source, paths in sources.items():
    for path in paths:
        url = f"https://raw.githubusercontent.com/{source}/{path}"
        print(url, flush=True)
        with urlopen(url, timeout=45) as response:
            body = response.read().decode("utf8")
        if path.endswith(".c"):
            body = body.split("* Quickstart", 1)[0].strip() + "\n*/"
        parts += [url, ("\n".join(line.rstrip() for line in body.splitlines())).strip()]
(root / "docs/app/NOTICE.txt").write_text("\n\n".join(parts) + "\n", encoding="utf8", newline="\n")
