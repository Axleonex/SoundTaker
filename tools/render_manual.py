"""Build the self-contained, offline Windows guide from docs/MANUAL.md."""

import argparse
import base64
from pathlib import Path
import re

import markdown


DOCS = Path(__file__).resolve().parents[1] / "docs"
PAGE = """<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<meta http-equiv="Content-Security-Policy" content="default-src 'none'; img-src data:; style-src 'unsafe-inline'">
<title>SoundTaker for Windows | Illustrated manual</title>
<style>
* {box-sizing:border-box}
html {scroll-padding-top:1.2rem}
body {margin:0; color:#172d40; background:#f5f8fa; font:17px/1.6 system-ui,sans-serif}
main {max-width:61rem; margin:auto; padding:clamp(1rem,5vw,4rem); background:white}
header {font-size:.8rem; font-weight:700; letter-spacing:.14em; text-transform:uppercase; color:#006456}
h1,h2 {line-height:1.2; text-wrap:balance; color:#102336}
h1 {font-size:clamp(2rem,5vw,3rem); margin:.45rem 0 1rem}
h2 {margin:2.6rem 0 1rem; padding-top:1.6rem; border-top:1px solid #cbd8df; font-size:1.55rem}
a {color:#00665b; text-underline-offset:.18em}
a:focus-visible {outline:3px solid #bf6a00; outline-offset:3px}
h1+p {font-size:1.12rem}
h1+p+p {background:#e6f6f3; border-radius:8px; padding:.8rem 1rem; line-height:2}
strong {color:#0e4251}
ol,ul {padding-left:1.6rem}
li {padding-left:.35rem; margin:.4rem 0}
li::marker {font-weight:700; color:#00665b}
img {max-width:100%; height:auto; display:block; margin:1.25rem auto}
table {border-collapse:collapse; width:100%; font-size:.95rem}
th,td {text-align:left; padding:.65em .8em; vertical-align:top; border-bottom:1px solid #cedbe2}
th {background:#e6eef2}
tr:nth-child(even) td {background:#f6f9fa}
td:first-child {width:36%}
code {font: .92em/1.5 Consolas,monospace; background:#edf2f5; padding:.08em .2em}
pre {padding:1em; background:#edf2f5; white-space:pre-wrap}
p,td,th,li,code {overflow-wrap:anywhere}
footer {margin-top:2.5rem}
@media(max-width:550px) {body{font-size:16px} th,td{padding:.45rem} td:first-child{width:39%}}
@media print {
    body {font-size:10pt; background:white}
    main {padding:0}
    h2 {break-after:avoid; margin-top:1rem; padding-top:1rem}
    tr,img,pre,ol {break-inside:avoid}
    footer {display:none}
}
</style>
</head>
<body>
<main id="start">
<header>Illustrated manual &nbsp; / &nbsp; Windows x64</header>
@BODY@
<footer><a href="#start">Back to the top</a></footer>
</main>
</body>
</html>
"""


def embed(match):
    path = DOCS / "images" / match.group(1)
    data = base64.b64encode(path.read_bytes()).decode("ascii")
    return f'src="data:image/png;base64,{data}"'


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("build", type=Path, help="CMake build directory")
    output = parser.parse_args().build / "SoundTaker Manual.html"
    body = markdown.markdown(
        (DOCS / "MANUAL.md").read_text(encoding="utf-8"),
        extensions=["tables", "toc", "fenced_code"],
    )
    body = re.sub(r'src="images/([a-z0-9-]+\.png)"', embed, body)
    if re.search(r'<img [^>]*src="(?!data:image/)', body):
        raise ValueError("All screenshots must be embedded for offline reading")
    ids = set(re.findall(r' id="([^"]+)"', body))
    missing = set(re.findall(r' href="#([^"]+)"', body)) - ids
    if missing:
        raise ValueError(f"Unknown guide sections: {sorted(missing)}")
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_text(PAGE.replace("@BODY@", body), encoding="utf-8")
    print(output)


if __name__ == "__main__":
    main()
