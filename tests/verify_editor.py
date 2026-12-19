"""Check the native editor's layout and first run on Windows (pywin32, Pillow).

Only message the offscreen instance created for this test. No system keyboard,
mouse, clipboard or other applications are involved.
"""
import argparse
import ctypes
from pathlib import Path
import subprocess
import tempfile
import time

from PIL import Image
import win32con as wc
import win32gui as gui
import win32process
import win32ui


def wait_for(condition, description):
    start = time.monotonic()
    while time.monotonic() - start < 15:
        value = condition()
        if value:
            return value
        time.sleep(0.04)
    raise AssertionError(description)


def capture(hwnd, target):
    _, _, width, height = gui.GetClientRect(hwnd)
    handle = gui.GetDC(hwnd)
    src = win32ui.CreateDCFromHandle(handle)
    dc = src.CreateCompatibleDC()
    bitmap = win32ui.CreateBitmap()
    bitmap.CreateCompatibleBitmap(src, width, height)
    original = dc.SelectObject(bitmap)
    try:
        assert ctypes.windll.user32.PrintWindow(hwnd, dc.GetSafeHdc(), 3)
        image = Image.frombytes("RGB", (width, height), bitmap.GetBitmapBits(True), "raw", "BGRX")
        image.save(target, quality=96, subsampling=0)
        assert len(image.getcolors(100000) or []) > 30, "Empty capture"
    finally:
        dc.SelectObject(original)
        gui.DeleteObject(bitmap.GetHandle())
        dc.DeleteDC()
        gui.ReleaseDC(hwnd, handle)


def check_size(hwnd, width, height):
    gui.SetWindowPos(hwnd, 0, -20000, -20000, width, height,
                     wc.SWP_NOACTIVATE | wc.SWP_NOZORDER | wc.SWP_SHOWWINDOW)
    gui.UpdateWindow(hwnd)
    _, _, w, h = gui.GetClientRect(hwnd)
    bounds = {}
    controls = []
    gui.EnumChildWindows(hwnd, lambda handle, _: controls.append(handle), None)
    for child in controls:
        assert gui.GetWindowLong(child, wc.GWL_STYLE) & wc.WS_VISIBLE
        rect = gui.GetWindowRect(child)
        x, y = gui.ScreenToClient(hwnd, rect[:2])
        r, b = gui.ScreenToClient(hwnd, rect[2:])
        assert 0 <= x < r <= w and 0 <= y < b <= h, (child, rect)
        for other, (ox, oy, ort, ob) in bounds.items():
            assert x >= ort or y >= ob or r <= ox or b <= oy, (other, gui.GetDlgCtrlID(child))
        bounds[gui.GetDlgCtrlID(child)] = (x, y, r, b)
    assert len(bounds) == 32, bounds
    print("Layout", w, h, len(bounds), "visible controls without overlaps")


def run(exe, directory, source=None):
    startup = subprocess.STARTUPINFO()
    startup.dwFlags = subprocess.STARTF_USESHOWWINDOW
    startup.wShowWindow = wc.SW_HIDE
    args = [exe] + ([source] if source else [])
    process = subprocess.Popen(args, startupinfo=startup)
    try:
        def own_window():
            handles = []
            gui.EnumWindows(lambda h, _: handles.append(h) if (
                win32process.GetWindowThreadProcessId(h)[1] == process.pid
                and gui.GetClassName(h) == "SoundTakerBeta") else None, None)
            return handles[0] if handles else None

        hwnd = wait_for(own_window, "No editor window")
        child = lambda i: gui.GetDlgItem(hwnd, i)

        def text(i):
            data = ctypes.create_unicode_buffer(512)
            ctypes.windll.user32.SendMessageW(child(i), wc.WM_GETTEXT, len(data), data)
            return data.value

        def press(i):
            assert gui.IsWindowEnabled(child(i)), text(i)
            gui.SendMessage(child(i), wc.BM_CLICK, 0, 0)

        wait_for(lambda: gui.GetDlgItem(hwnd, 131), "Missing first-run guide")
        check_size(hwnd, 1030, 500)
        if not source:
            assert "1 / 3" in text(131)
            capture(hwnd, directory / "minimum.png")
        check_size(hwnd, 1200, 740)
        if not source:
            capture(hwnd, directory / "start.png")
            press(130)
        wait_for(lambda: "2 / 3" in text(131), "Audio did not open")
        if source:
            capture(hwnd, directory / "audio.png")
        press(102)
        wait_for(lambda: "3 / 3" in text(131), "Missing draft")
        assert "Draft ready" in text(123), text(123)
        print(text(123))
        if not source:
            assert "19 notes" in text(123)
        press(125)
        press(125)
        capture(hwnd, directory / ("note.jpg" if source else "demo.png"))
        previous = int(text(121))
        gui.SendMessage(child(121), wc.WM_SETTEXT, 0, str(previous+1))
        press(115)
        assert int(text(121)) == previous + 1
        if source:
            capture(hwnd, directory / "edit.png")
        press(111)
        assert int(text(121)) == previous
        press(112)
        assert int(text(121)) == previous + 1
        press(111)
        press(111)
        wait_for(lambda: "*" not in gui.GetWindowText(hwnd), "Undo did not restore clean state")
        gui.PostMessage(hwnd, wc.WM_CLOSE, 0, 0)
        assert process.wait(timeout=5) == 0
    finally:
        if process.poll() is None:
            process.terminate()
            process.wait(timeout=5)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("exe", type=Path)
    parser.add_argument("--output", type=Path)
    parser.add_argument("--wav", type=Path)
    args = parser.parse_args()
    ctypes.windll.user32.SetProcessDPIAware()
    with tempfile.TemporaryDirectory() as temp:
        out = args.output or Path(temp)
        out.mkdir(parents=True, exist_ok=True)
        run(args.exe.resolve(), out)
        if args.wav:
            run(args.exe.resolve(), out, args.wav.resolve())
