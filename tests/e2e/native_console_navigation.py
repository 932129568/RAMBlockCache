"""Exercise the built Windows host and WebView2 with controlled loopback failures."""

import argparse
import ctypes
from ctypes import wintypes
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import threading
import time


def until(probe, seconds, label):
    deadline = time.monotonic() + seconds
    while time.monotonic() < deadline:
        result = probe()
        if result:
            return result
        time.sleep(0.05)
    raise AssertionError(f"Timed out waiting for {label}")


def run(host_exe, scenario):
    # Use the real console entry markup. Its module gets a 404 on the first load.
    entry = ((Path(__file__).resolve().parents[2] / "src/ui/web/index.html").read_bytes()
             if scenario == "module-404" else None)
    user = ctypes.WinDLL("user32", use_last_error=True)
    enum_proc = ctypes.WINFUNCTYPE(wintypes.BOOL, wintypes.HWND, wintypes.LPARAM)
    user.EnumWindows.argtypes = [enum_proc, wintypes.LPARAM]
    user.GetWindowThreadProcessId.argtypes = [wintypes.HWND, ctypes.POINTER(wintypes.DWORD)]
    user.GetClassNameW.argtypes = [wintypes.HWND, wintypes.LPWSTR, ctypes.c_int]
    user.PostMessageW.argtypes = [wintypes.HWND, wintypes.UINT, wintypes.WPARAM, wintypes.LPARAM]
    user.ShowWindowAsync.argtypes = [wintypes.HWND, ctypes.c_int]
    user.IsWindowVisible.argtypes = [wintypes.HWND]
    user.IsIconic.argtypes = [wintypes.HWND]
    user.SetProcessDpiAwarenessContext.argtypes = [wintypes.HANDLE]
    user.SetProcessDpiAwarenessContext(-4)

    def window(pid, class_name):
        found = []

        @enum_proc
        def visit(hwnd, _):
            owner = wintypes.DWORD()
            user.GetWindowThreadProcessId(hwnd, ctypes.byref(owner))
            if owner.value == pid and user.IsWindowVisible(hwnd):
                name = ctypes.create_unicode_buffer(96)
                user.GetClassNameW(hwnd, name, len(name))
                if name.value == class_name:
                    found.append(hwnd)
                    return False
            return True

        user.EnumWindows(visit, 0)
        return next(iter(found), None)

    started = time.monotonic()
    requests = []
    hello = threading.Event()
    bridge_up = threading.Event()
    serve_page = threading.Event()
    if scenario != "bridge-down":
        bridge_up.set()
    if scenario not in {"persistent", "bridge-down"}:
        serve_page.set()

    class Handler(BaseHTTPRequestHandler):
        def do_GET(self):
            path = self.path.split("?")[0]
            requests.append((path, round(time.monotonic() - started, 3)))
            code, body = 200, b""
            if path in {"/api/ready", "/api/health"}:
                code = 200 if bridge_up.is_set() else 503
            elif path == "/":
                first = sum(p == "/" for p, _ in requests) == 1
                if not serve_page.is_set() or (scenario == "http-failure" and first):
                    code, body = 503, b"Service temporarily unavailable"
                elif scenario == "no-script" and first:
                    body = b"<html><title>Entry script unavailable</title></html>"
                elif entry and first:
                    body = entry
                else:
                    body = b"""<!doctype html><title>Console ready</title><script>
                    chrome.webview.addEventListener('message', event => {
                      if (event.data.type === 'rbc-window-state') fetch('/host-ack');
                    });
                    chrome.webview.postMessage({type:'rbc-web-ready'});
                    </script>"""
            elif path == "/host-ack":
                hello.set()
            else:
                code = 404
            self.send_response(code)
            self.send_header("Content-Type", "text/html; charset=utf-8")
            self.send_header("Cache-Control", "no-store")
            self.send_header("Content-Length", str(len(body)))
            try:
                self.end_headers()
                if body:
                    self.wfile.write(body)
            except (BrokenPipeError, ConnectionAbortedError, ConnectionResetError):
                # The owned WebView may close while sending its final acknowledgement.
                pass

        def log_message(self, *_):
            pass

    def count(path):
        return sum(p == path for p, _ in requests)

    with ThreadingHTTPServer(("127.0.0.1", 5199), Handler) as server, tempfile.TemporaryDirectory(
        prefix="rbc-nav-", ignore_cleanup_errors=True
    ) as folder:
        worker = threading.Thread(target=server.serve_forever, daemon=True)
        worker.start()
        # Isolate daemon discovery as well as the user profile. The relay owns port 5199.
        stage = Path(folder)
        runtime = shutil.copy2(host_exe, stage)
        for name in ["WebView2Loader.dll", "shaders"]:
            source = host_exe.parent / name
            if source.is_file():
                shutil.copy2(source, stage)
            elif source.is_dir():
                shutil.copytree(source, stage / name)
        startup = subprocess.STARTUPINFO()
        startup.dwFlags = subprocess.STARTF_USESHOWWINDOW
        startup.wShowWindow = 4 if scenario == "healthy" else 2  # SW_SHOWNOACTIVATE or SW_SHOWMINIMIZED
        env = dict(os.environ, WEBVIEW2_USER_DATA_FOLDER=str(stage / "profile"))
        host = subprocess.Popen([runtime], cwd=stage, env=env, startupinfo=startup)
        hwnd = None
        try:
            hwnd = until(lambda: window(host.pid, "RAMBlockCache_V11_LiquidHost"), 10, "host window")
            if scenario in {"persistent", "bridge-down"}:
                target = "/" if scenario == "persistent" else "/api/ready"
                until(lambda: count(target) >= 2, 12, "bounded retry")
                time.sleep(1.2)
                assert count(target) == 2, requests
                assert not window(host.pid, "#32770"), "minimized host opened a dialog"
                if scenario == "bridge-down":
                    assert count("/") == 0, requests
                user.ShowWindowAsync(hwnd, 9)  # SW_RESTORE
                dialog = until(lambda: window(host.pid, "#32770"), 3, "recovery dialog")
                serve_page.set()
                bridge_up.set()
                if scenario == "persistent":
                    user.PostMessageW(dialog, 0x0111, 4, 0)  # IDRETRY
                else:
                    user.PostMessageW(dialog, 0x0111, 2, 0)  # IDCANCEL, then retry via tray
                    until(lambda: not window(host.pid, "#32770"), 3, "dialog dismissal")
                    user.PostMessageW(hwnd, 0x0111, 4002, 0)
            if not hello.wait(28 if scenario == "no-script" else 9):
                raise AssertionError(f"Console never acknowledged readiness: {requests}")
            ready_time = time.monotonic() - started
            if entry:
                assert count("/src/main.tsx") == 1, requests
            expected_reads = {"persistent": 3, "bridge-down": 1, "healthy": 1}.get(scenario, 2)
            assert count("/") == expected_reads, requests
            checks = count("/api/ready")
            user.PostMessageW(hwnd, 0x0111, 4002, 0)
            until(lambda: count("/api/ready") > checks, 5, "healthy tray check")
            time.sleep(0.4)
            assert count("/") == expected_reads and not window(host.pid, "#32770"), requests
            reset_bounds = None
            if scenario == "healthy":
                class MonitorInfo(ctypes.Structure):
                    _fields_ = [("size", wintypes.DWORD), ("monitor", wintypes.RECT),
                                ("work", wintypes.RECT), ("flags", wintypes.DWORD)]

                user.MonitorFromWindow.argtypes = [wintypes.HWND, wintypes.DWORD]
                user.MonitorFromWindow.restype = wintypes.HANDLE
                user.GetMonitorInfoW.argtypes = [wintypes.HANDLE, ctypes.POINTER(MonitorInfo)]
                user.GetWindowRect.argtypes = [wintypes.HWND, ctypes.POINTER(wintypes.RECT)]
                info = MonitorInfo()
                info.size = ctypes.sizeof(info)
                assert user.GetMonitorInfoW(user.MonitorFromWindow(hwnd, 2), ctypes.byref(info))
                work = info.work
                w, h = min(1280, work.right - work.left), min(820, work.bottom - work.top)
                x, y = work.left + (work.right - work.left - w) // 2, work.top + (work.bottom - work.top - h) // 2
                reset_bounds = [x, y, x + w, y + h]

                def centered():
                    rect = wintypes.RECT()
                    return user.GetWindowRect(hwnd, ctypes.byref(rect)) and [
                        rect.left, rect.top, rect.right, rect.bottom
                    ] == reset_bounds

                if not user.IsWindowVisible(hwnd) or user.IsIconic(hwnd) or not centered():
                    raise AssertionError(f"initial window is outside the expected work area {reset_bounds}")
                client = wintypes.RECT()
                user.GetClientRect.argtypes = [wintypes.HWND, ctypes.POINTER(wintypes.RECT)]
                if not user.GetClientRect(hwnd, ctypes.byref(client)) or (client.right, client.bottom) != (w, h):
                    raise AssertionError(f"client size {client.right}x{client.bottom}, expected {w}x{h}")
                # Move only this test instance so a missing reset handler cannot pass.
                user.SetWindowPos.argtypes = [wintypes.HWND, wintypes.HWND, ctypes.c_int, ctypes.c_int,
                                              ctypes.c_int, ctypes.c_int, wintypes.UINT]
                if not user.SetWindowPos(hwnd, None, x + 11, y + 7, 0, 0, 0x0015):
                    raise AssertionError("cannot move the test window")
                until(lambda: not centered(), 2, "test displacement before tray reset")
                user.PostMessageW(hwnd, 0x0111, 4004, 0)
                until(centered, 4, "tray window reset to the centered work area")
            return {"scenario": scenario, "ready_seconds": round(ready_time, 3),
                    "document_requests": expected_reads, "reset_bounds": reset_bounds, "requests": requests}
        finally:
            dialog = window(host.pid, "#32770")
            if dialog:
                user.PostMessageW(dialog, 0x0111, 2, 0)
            if hwnd:
                user.PostMessageW(hwnd, 0x0010, 0, 0)
            try:
                code = host.wait(5)
            except subprocess.TimeoutExpired:
                host.kill()
                host.wait()
                raise AssertionError("Host failed to shut down")
            finally:
                server.shutdown()
                worker.join()
            if code:
                raise AssertionError(f"Host exited with {code}")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("host", type=Path)
    parser.add_argument("cases", nargs="*")
    args = parser.parse_args()
    known = ["http-failure", "no-script", "module-404", "persistent", "bridge-down", "healthy"]
    if any(case not in known for case in args.cases):
        parser.error(f"unknown case; supported cases are {known}")
    for case in args.cases or known:
        print(json.dumps(run(args.host.resolve(strict=True), case)), flush=True)
