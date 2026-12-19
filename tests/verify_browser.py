"""Offline browser smoke test. Serve docs under the GitHub Pages project path."""
import argparse
import contextlib
import io
import json
import math
from http.server import SimpleHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
import struct
import tempfile
import threading
import wave
import zipfile
import xml.etree.ElementTree as ET

from playwright.sync_api import sync_playwright, expect

ROOT = Path(__file__).resolve().parents[1]


class Pages(SimpleHTTPRequestHandler):
    def do_GET(self):
        if not self.path.startswith("/SoundTaker/"):
            return self.send_error(404)
        self.path = self.path[len("/SoundTaker"):]
        return super().do_GET()

    def log_message(self, *_):
        pass


@contextlib.contextmanager
def serve():
    with ThreadingHTTPServer(("127.0.0.1", 0), lambda *a: Pages(*a, directory=ROOT / "docs")) as server:
        thread = threading.Thread(target=server.serve_forever, daemon=True)
        thread.start()
        try:
            yield f"http://127.0.0.1:{server.server_port}/SoundTaker/"
        finally:
            server.shutdown()
            thread.join()


def recording(rate):
    data = io.BytesIO()
    with wave.open(data, "wb") as wav:
        wav.setparams((1, 2, rate, 0, "NONE", ""))
        for freq in (220, 330, 440):
            wav.writeframes(b"".join(struct.pack("<h", int(14000 * math.sin(2*math.pi*freq*i/rate)))
                                     for i in range(rate//3)) + bytes(2*(rate//8)))
    return data.getvalue()


def verify(url, output, channel, media):
    with sync_playwright() as p:
        browser = p.chromium.launch(channel=channel)
        context = browser.new_context(viewport={"width": 1344, "height": 860})
        page = context.new_page()
        errors, requests = [], []
        page.on("pageerror", lambda e: errors.append(str(e)))
        context.on("request", lambda req: requests.append((req.method, req.url)))
        page.on("dialog", lambda d: d.accept())
        page.set_default_timeout(12000)
        one = page.locator

        def open_files(files, picker="#picker"):
            one(picker).set_input_files(files)
            expect(one("#busy")).to_be_hidden(timeout=30000)

        def export(kind):
            with page.expect_download() as event:
                if kind == "project":
                    one("#save").click()
                else:
                    one("#export").click()
                    one(f'[data-format="{kind}"]').click()
            path = output / event.value.suggested_filename
            event.value.save_as(path)
            return path

        page.goto(url)
        expect(one(".bar")).to_have_count(19, timeout=20000)
        page.evaluate("navigator.serviceWorker.ready.then(()=>true)")
        expect(one("#offline")).to_contain_text("Ready offline")
        assert page.evaluate("matchMedia('(display-mode: browser)').matches")
        assert page.evaluate("fetch('manifest.webmanifest').then(r=>r.json()).then(m=>m.icons.length===2)")
        for width, height in [(320, 690), (390, 844), (768, 800), (1014, 740), (1344, 860)]:
            page.set_viewport_size(dict(width=width, height=height))
            page.wait_for_timeout(100)
            assert page.evaluate("document.body.scrollWidth <= innerWidth")
            assert page.evaluate("""[...document.querySelectorAll('.row button,#fields input,.monitor button')]
                .every(el=>el.getBoundingClientRect().right <= innerWidth && el.clientWidth>0 && el.clientWidth>=el.scrollWidth-1)""")
            print("Layout", width, page.evaluate("[document.body.scrollHeight, document.querySelector('#grid').clientHeight]"))
            if width in (390, 1344):
                page.screenshot(path=output / f"editor-{width}.png", full_page=True)
        for control, panel in [("help", "guide"), ("downloads", "apps")]:
            one("#"+control).click()
            expect(one("#"+panel)).to_be_visible()
            page.keyboard.press("Escape")
        one("#downloads").click()
        links = one("#apps a[href$='.zip']")
        assert links.count() == 4
        for link, kind in zip(links.all(), ("Complete", "Standalone", "Live", "Vamp")):
            assert f"/SoundTaker-{kind}-Windows-x64-" in link.get_attribute("href")
        expect(one("#apps table")).to_contain_text("LMMS")
        expect(one("#apps table")).to_contain_text("Project → Open")
        expect(one("#apps a[href$='.tar.gz']")).to_have_count(1)
        expect(one("#apps a[href$='/SoundTaker.ny']")).to_have_count(1)
        for width in [320, 390, 1344]:
            page.set_viewport_size(dict(width=width, height=860))
            assert one("#apps").evaluate("el=>el.scrollWidth<=el.clientWidth")
            page.screenshot(path=output / f"downloads-{width}.png")
        page.keyboard.press("Escape")
        expect(one("#open")).to_have_class("primary")
        one("#hear").click()
        one("#listen").click()
        one("#play").click()
        expect(one("#seek")).not_to_have_value("0")
        one("#notes").click()
        one("#loop").click()
        one("#stop").click()
        expect(one("#seek")).to_have_value("0")
        one("#in").click()
        expect(one("#scale")).to_have_text("2×")
        one("#fit").click()
        bar = one(".bar.selected").bounding_box()
        x, y = bar["x"]+6, bar["y"]+5
        page.mouse.move(x, y)
        page.mouse.down()
        page.mouse.move(x, y-18, steps=3)
        page.mouse.up()
        expect(one("#pitch")).to_have_text("F4")
        page.keyboard.press("ArrowUp")
        expect(one("#pitch")).to_have_text("F#4")
        one("#undo").click()
        one("#redo").click()
        one("#delete").click()
        expect(one(".bar")).to_have_count(18)
        one("#undo").click()
        expect(one("#pitch")).to_have_text("F#4")
        one("#end").fill("1.425")
        one("#midi").fill("67")
        one("#apply").click()
        expect(one("#pitch")).to_have_text("G4")
        expect(one("#end")).to_have_value("1.425000")
        one("#grid").press("Control+ArrowDown")
        expect(one("#pitch")).to_have_text("F#4")
        one("#transcribe").click()
        expect(one("#busy")).to_be_hidden(timeout=20000)
        expect(one("#midi")).to_have_value("52")
        one("#undo").click()
        expect(one("#pitch")).to_have_text("F#4")
        one("#end").fill("2")
        one("#apply").click()
        expect(one("#status")).to_contain_text("adjacent notes")
        one("#end").fill("1.425000")
        one("#apply").click()
        saved = export("project")
        with zipfile.ZipFile(saved) as z:
            assert z.testzip() is None and len(z.namelist()) == 2
            for ext in ("stk", "wav"):
                name = "Cedar melody."+ext
                (output / name).write_bytes(z.read(name))
        parts = {ext: export(ext) for ext in ("mid", "mmp", "csv", "txt", "labels.txt", "wav", "stk", "json")}
        song = ET.parse(parts["mmp"])
        assert song.find("head").get("bpm") == "120"
        edited = song.findall(".//pattern/note")[3]
        assert int(edited.get("key")) + 12 == 66
        assert int(edited.get("pos")) + int(edited.get("len")) == round(1.425 * 96)
        assert parts["mid"].read_bytes().startswith(b"MThd")
        with zipfile.ZipFile(export("all")) as z:
            assert z.testzip() is None and len(z.namelist()) == 8
            for path in parts.values():
                assert path.read_bytes() == z.read(path.name)
        context.set_offline(True)
        page.reload()
        expect(one(".bar")).to_have_count(19, timeout=20000)
        open_files(saved, "#projects")
        assert not one("#problem").is_visible(), one("#message").inner_text()
        one(".bar").nth(3).click()
        expect(one("#pitch")).to_have_text("F#4")
        expect(one("#end")).to_have_value("1.425000")
        one("#saveAs").click()
        one("#projectName").fill("Named take")
        with page.expect_download() as event:
            one("#nameForm button").click()
        assert event.value.suggested_filename == "Named take-project.zip"
        with zipfile.ZipFile(event.value.path()) as z:
            assert set(z.namelist()) == {"Named take.wav", "Named take.stk"}
        one("#transcribe").click()
        one("#cancel").click()
        expect(one("#pitch")).to_have_text("F#4")
        print("Demo, playback, editing, history, downloads, offline reload and project reopen passed")
        for rate in (44100, 48000):
            wav = output / f"tones-{rate}.wav"
            wav.write_bytes(recording(rate))
            open_files(wav)
            assert not one("#problem").is_visible(), one("#message").inner_text()
            data = json.loads(export("json").read_text())
            assert data["source"]["sample_rate"] == rate
            assert [n["midi"] for n in data["notes"]] == [57, 64, 69]
            events = ET.parse(export("mmp")).findall(".//pattern/note")
            assert [int(n.get("key")) + 12 for n in events] == [57, 64, 69]
            for event, n in zip(events, data["notes"]):
                assert abs(int(event.get("pos")) - n["start_sample"] * 96 / rate) <= 0.5
            one("#stop").click()
            one("#delete").click()
            one("#add").click()
            expect(one(".bar")).to_have_count(3)
        for file in media:
            open_files(file)
            assert not one("#problem").is_visible(), one("#message").inner_text()
            expect(one("#filename")).to_have_text(file.name)
            assert one(".bar").count() > 0
            saved_media = export("all")
            if (file.parent / "reference/notes.mid").exists():
                with zipfile.ZipFile(saved_media) as z:
                    for actual, ref in [("mid", "notes.mid"), ("txt", "notes.txt"), ("labels.txt", "audacity-labels.txt")]:
                        assert z.read(file.stem+"."+actual) == (file.parent/"reference"/ref).read_bytes(), ref
            print("Imported and exported", file)
        open_files([parts["stk"], wav])
        expect(one("#message")).to_contain_text("does not match")
        page.keyboard.press("Escape")
        open_files({"name": "broken.wav", "mimeType": "audio/wav", "buffer": b"not music"})
        expect(one("#problem")).to_be_visible()
        page.keyboard.press("Escape")
        open_files([parts["stk"], parts["wav"]])
        expect(one(".bar")).to_have_count(19)
        one("#example").click()
        expect(one("#busy")).to_be_visible()
        one("#cancel").click()
        expect(one("#demo")).to_be_hidden()
        one("#example").click()
        expect(one("#demo")).to_be_visible(timeout=20000)
        expect(one("#midi")).to_have_value("64")
        assert not errors, errors
        # Edge's own downloads panel fetches local icons through edge://.
        unexpected = [(method, target) for method, target in requests
                      if method != "GET" or not target.startswith((url, "edge://", "chrome://", "blob:"+url.split("/SoundTaker/")[0]))]
        assert not unexpected, unexpected
        print("Offline transcription, error recovery and network checks passed")
        browser.close()


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--url")
    parser.add_argument("--channel")
    parser.add_argument("--output", type=Path)
    parser.add_argument("media", type=Path, nargs="*")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as temp, serve() as local:
        out = args.output or Path(temp)
        out.mkdir(exist_ok=True, parents=True)
        verify(args.url or local, out, args.channel, args.media)
