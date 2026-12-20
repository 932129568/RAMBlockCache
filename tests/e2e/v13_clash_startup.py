"""Windows VM only. Launch an extracted Clash Verge Rev with a new, empty profile.
Compare direct and concurrent rbprewarm starts. Never clear the system cache.
"""
import argparse
import base64
import ctypes as ct
from ctypes import wintypes as wt
import json
import os
from pathlib import Path
import subprocess as sp
import threading
import time
import winreg
import _winapi

from v13_launch_metrics import GuestDisk, capture_image_pages, job_metrics
from v13_startup_trace import retry_phases, sidecar_phases
from v13_startup_trials import (COMPACT, DEFERRED, LEARNED, PREFIX, file_identity, order, summarize,
                                verify_response, worker_request)

APP_ID = "io.github.clash-verge-rev.clash-verge-rev"
REG = r"Software\Microsoft\Windows\CurrentVersion\Internet Settings"
K = ct.WinDLL("kernel32", use_last_error=True)
U = ct.WinDLL("user32")
K.CreateJobObjectW.restype = wt.HANDLE
K.SetInformationJobObject.argtypes = [wt.HANDLE, wt.INT, wt.LPVOID, wt.DWORD]
K.AssignProcessToJobObject.argtypes = [wt.HANDLE, wt.HANDLE]
K.ResumeThread.argtypes = [wt.HANDLE]
K.GetProcessIoCounters.argtypes = [wt.HANDLE, wt.LPVOID]
VISIT = ct.WINFUNCTYPE(wt.BOOL, wt.HWND, wt.LPARAM)
UIA = r"""
$ErrorActionPreference='Stop'
Add-Type -AssemblyName UIAutomationClient,UIAutomationTypes
$AE=[System.Windows.Automation.AutomationElement]
$scope=[System.Windows.Automation.TreeScope]::Descendants
$any=[System.Windows.Automation.Condition]::TrueCondition
$null=$AE::RootElement
[Console]::WriteLine('ready')
while ($line=[Console]::ReadLine()) {
    $timer=[Diagnostics.Stopwatch]::StartNew()
    $seen=@()
    while ($timer.ElapsedMilliseconds -lt 15000) {
        try {
            $root=$AE::FromHandle([IntPtr][long]$line)
            $seen=@(foreach ($item in $root.FindAll($scope,$any)) {
                if (!$item.Current.IsOffscreen) { $item.Current.Name }
            })
            if (($seen -contains 'Home') -and ($seen -contains 'Settings')) {break}
        } catch {}
        Start-Sleep -Milliseconds 20
    }
    if (($seen -contains 'Home') -and ($seen -contains 'Settings')) {
        [Console]::WriteLine('ok')
    } else {
        [Console]::WriteLine('timeout '+($seen -join ' ').Substring(0,[Math]::Min(160,($seen -join ' ').Length)))
    }
}
"""


def proxy_state():
    result = {}
    for path, names in (
        (REG, ("ProxyEnable", "ProxyServer", "ProxyOverride", "AutoConfigURL")),
        (REG + r"\Connections", ("DefaultConnectionSettings", "SavedLegacySettings")),
    ):
        with winreg.OpenKey(winreg.HKEY_CURRENT_USER, path) as key:
            for name in names:
                try:
                    result[name] = winreg.QueryValueEx(key, name)
                except FileNotFoundError:
                    result[name] = None
    return result


def restore_proxy(before):
    after = proxy_state()
    changed = [name for name in before if before[name] != after[name]]
    if not changed:
        return
    print("Restoring " + ", ".join(changed), flush=True)
    for name in changed:
        path = REG + r"\Connections" if name.endswith("Settings") else REG
        with winreg.OpenKey(winreg.HKEY_CURRENT_USER, path, 0, winreg.KEY_SET_VALUE) as key:
            if before[name] is None:
                winreg.DeleteValue(key, name)
            else:
                value, kind = before[name]
                winreg.SetValueEx(key, name, 0, kind, value)
    wininet = ct.WinDLL("wininet", use_last_error=True)
    for option in (39, 37):  # INTERNET_OPTION_SETTINGS_CHANGED, REFRESH
        checked(wininet.InternetSetOptionW(None, option, None, 0))
    time.sleep(0.3)
    check_proxy(before, "after restore")


def check_proxy(before, phase):
    after = proxy_state()
    changed = [name for name in before if before[name] != after[name]]
    if changed:
        raise RuntimeError(f"Proxy fields changed {phase}: {changed}")


def receive(child, timeout):
    # A stalled external observer must not leave the application running.
    timer = threading.Timer(timeout, child.kill)
    timer.start()
    try:
        data = child.stdout.readline()
        if not data:
            raise RuntimeError("Observer or worker timed out or exited")
        return data.strip()
    finally:
        timer.cancel()


def window(pid):
    found = []

    @VISIT
    def visit(hwnd, _):
        owner = wt.DWORD()
        h = wt.HWND(hwnd)
        U.GetWindowThreadProcessId(h, ct.byref(owner))
        if owner.value == pid and U.IsWindowVisible(h) and not U.IsIconic(h):
            rect = wt.RECT()
            if (U.GetClientRect(h, ct.byref(rect)) and rect.right >= 400 and rect.bottom >= 250
                    and U.SendMessageTimeoutW(h, 0, 0, 0, 2, 100, None)):
                found.append(hwnd)
                return False
        return True

    U.EnumWindows(visit, 0)
    return found[0] if found else None


def checked(ok):
    if not ok:
        raise ct.WinError(ct.get_last_error())


def send(pipe, line):
    pipe.stdin.write(line + b"\n")
    pipe.stdin.flush()


def run_one(exe, env, mode, worker, observer, proxy, restore, disk, *,
            request=None, training_path=None, observe_core=False):
    check_proxy(proxy, "before launch")
    job = K.CreateJobObjectW(None, None)
    checked(job)
    proc = thread = None
    try:
        # JOBOBJECT_EXTENDED_LIMIT_INFORMATION on x64, KILL_ON_JOB_CLOSE.
        limits = ct.create_string_buffer(144)
        wt.DWORD.from_buffer(limits, 16).value = 0x2000
        checked(K.SetInformationJobObject(job, 9, limits, len(limits)))
        before_bytes, before_ops = disk.sample()
        wall_start = time.time_ns()
        start = time.perf_counter()
        if request is not None and mode != DEFERRED:
            send(worker, request[0])
        proc, thread, pid, _ = _winapi.CreateProcess(
            str(exe), sp.list2cmdline([str(exe)]), None, None, False,
            4, env, str(exe.parent), sp.STARTUPINFO())  # CREATE_SUSPENDED
        if not K.AssignProcessToJobObject(job, proc):
            _winapi.TerminateProcess(proc, 1)
            checked(False)
        checked(K.ResumeThread(thread) != -1)
        resumed = time.perf_counter()
        while not (hwnd := window(pid)):
            if _winapi.WaitForSingleObject(proc, 10) == 0:
                raise RuntimeError(f"Verge exited early: {_winapi.GetExitCodeProcess(proc)}")
            if time.perf_counter() - start > 20:
                raise TimeoutError("No responsive window")
        native = time.perf_counter()
        wall_window = time.time_ns()
        if training_path:
            # Training only. Never query page residency during a timed trial.
            pages = capture_image_pages(proc, training_path)
        send(observer, str(hwnd).encode())
        if mode == DEFERRED:
            send(worker, request[0])
        reply = receive(observer, 20)
        ready = time.perf_counter()
        wall_ui = time.time_ns()
        accounting = job_metrics(job)
        after_bytes, after_ops = disk.sample()
        if reply != b"ok":
            raise RuntimeError(f"Home/Settings unavailable: {reply!r}")
        io = (ct.c_ulonglong * 6)()
        checked(K.GetProcessIoCounters(proc, ct.byref(io)))
        report = dict(mode=mode, main_pid=pid, window_ms=round((native-start)*1000, 2),
                      resume_ms=round((resumed-start)*1000, 2),
                      resume_to_window_ms=round((native-resumed)*1000, 2),
                      window_to_ui_ms=round((ready-native)*1000, 2),
                      ui_ms=round((ready-start)*1000, 2), main_read_transfer=io[3],
                      **accounting)
        report.update(guest_read_bytes=after_bytes-before_bytes, guest_read_ops=after_ops-before_ops)
        if training_path:
            report["resident_image_pages"] = pages
        if request is not None:
            response = json.loads(receive(worker, 5))
            verify_response(response, request[1])
            report["worker"] = response
        time.sleep(1.5)
        logs = Path(os.environ["APPDATA"]) / APP_ID / "logs"
        def observe(path, parse):
            wall_stop = time.time_ns()
            stopped = time.perf_counter()
            clocks = ((wall_window, native), (wall_ui, ready), (wall_stop, stopped))
            if any(abs((w-wall_start)/1e9 - (t-start)) > 0.010 for w, t in clocks):
                return {"status": "clock_change"}
            bounds = [w // 1_000_000 for w in (wall_start, wall_window, wall_ui, wall_stop)]
            try:
                with path.open(encoding="utf8", errors="replace") as lines:
                    return parse(lines, bounds)
            except (OSError, ValueError, OverflowError):
                return {"status": "unavailable"}

        # Only read diagnostic logs after the original UI sample. Limit the
        # observation period even if the backend never starts or logs nothing.
        while True:
            sidecar = observe(logs / "sidecar/sidecar_latest.log", sidecar_phases)
            remaining = ready + 5 - time.perf_counter()
            if (not observe_core or remaining <= 0 or sidecar["status"] == "clock_change"
                    or "listener_minus_ui_ms" in sidecar):
                break
            time.sleep(min(remaining, 0.2))
        report["sidecar"] = sidecar
        report["connection_warnings"] = observe(logs / "latest.log", retry_phases)
        if observe_core:
            late_bytes, late_ops = disk.sample()
            report["post_ui_observation"] = dict(duration_ms=round((time.perf_counter()-ready)*1000, 2),
                                                 guest_read_bytes=late_bytes-after_bytes,
                                                 guest_read_ops=late_ops-after_ops)
        current = proxy_state()
        report["proxy_fields_changed"] = [k for k in current if current[k] != proxy[k]]
        if not restore:
            check_proxy(proxy, "during launch")
        return report
    finally:
        # WM_CLOSE hides Verge in the tray. Close only this isolated process tree.
        _winapi.CloseHandle(job)
        if thread:
            _winapi.CloseHandle(thread)
        if proc:
            _winapi.WaitForSingleObject(proc, 5000)
            _winapi.CloseHandle(proc)
        time.sleep(1)
        if restore:
            restore_proxy(proxy)
        check_proxy(proxy, "after launch")


def child(command):
    return sp.Popen(command, stdin=sp.PIPE, stdout=sp.PIPE, creationflags=sp.CREATE_NO_WINDOW)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("exe", type=Path)
    parser.add_argument("worker", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--pairs", type=int, default=4, choices=range(0, 21))
    parser.add_argument("--mib", type=int, default=16, choices=range(1, 65))
    third = parser.add_mutually_exclusive_group()
    third.add_argument("--planner", type=Path, help="rbc-startup.exe to learn image ranges")
    parser.add_argument("--max-ranges", type=int, help="compare direct, unrestricted and capped learned plans")
    third.add_argument("--after-window", action="store_true",
                       help="Compare the same prefix submitted before launch and after first window")
    parser.add_argument("--restore-proxy", action="store_true",
                        help="Allow temporary proxy changes and restore original settings after each run")
    parser.add_argument("--observe-core", action="store_true",
                        help="Observe sidecar logs up to 5 s after UI and sample post-UI guest disk totals")
    args = parser.parse_args()
    exe = args.exe.resolve(strict=True)
    planner = args.planner.resolve(strict=True) if args.planner else None
    if args.max_ranges is not None and (not planner or not 1 <= args.max_ranges <= 1024):
        parser.error("--max-ranges requires --planner and a value from 1 to 1024")
    if (planner or args.after_window) and (not args.pairs or args.pairs % 6):
        parser.error("Use 6, 12 or 18 matched groups for three-way tests (--pairs)")
    identity = file_identity(exe)
    budget = args.mib << 20
    requests = {PREFIX: worker_request(exe, identity[2], budget)}
    if args.after_window:
        requests[DEFERRED] = requests[PREFIX]
    if ct.sizeof(ct.c_void_p) != 8 or exe.name.lower() != "clash-verge.exe":
        parser.error("Requires x64 Python and extracted clash-verge.exe")
    active = sp.check_output(["tasklist.exe", "/FO", "CSV", "/NH"]).lower()
    if any(name in active for name in (b'clash-verge.exe', b'verge-mihomo', b'clash-verge-service')):
        parser.error("Existing Verge session or service")
    roaming = Path(os.environ["APPDATA"]) / APP_ID
    local = Path(os.environ["LOCALAPPDATA"]) / APP_ID
    if os.path.lexists(roaming) or os.path.lexists(local):
        parser.error("Refusing to use an existing Verge profile")
    proxy = proxy_state()
    if not args.restore_proxy and ((proxy["ProxyEnable"] or (0,))[0] or (proxy["AutoConfigURL"] or ("",))[0]):
        parser.error("Verge may clear active proxy or PAC settings. Use an isolated Windows test account.")
    out = args.output.resolve()
    out.mkdir(exist_ok=False)
    env = dict(os.environ, WEBVIEW2_USER_DATA_FOLDER=str(out / "webview"),
               WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS="--force-renderer-accessibility")
    code = base64.b64encode(UIA.encode("utf-16le")).decode()
    results = []
    roaming.mkdir()
    try:
        (roaming / "verge.yaml").write_text(
            "language: en\nenable_tun_mode: false\nenable_system_proxy: false\n"
            "enable_auto_launch: false\nenable_proxy_guard: false\nenable_silent_start: false\n"
            "enable_global_hotkey: false\nauto_check_update: false\n", encoding="utf8")
        with GuestDisk() as disk, \
                child(["powershell.exe", "-NoProfile", "-EncodedCommand", code]) as observer, \
                child([str(args.worker.resolve(strict=True)), "--worker", "--budget-mib", str(args.mib)]) as worker:
            if receive(observer, 20) != b"ready":
                raise RuntimeError("UI Automation did not start")
            if json.loads(receive(worker, 10)) != {"ready": True}:
                raise RuntimeError("Prewarm worker did not start")
            def measure(mode, group=0, sample=None):
                if file_identity(exe) != identity:
                    raise RuntimeError("Executable changed during the batch")
                row = run_one(exe, env, mode, worker, observer, proxy, args.restore_proxy,
                              disk, request=requests.get(mode), training_path=sample, observe_core=args.observe_core)
                row["group"] = group
                print(json.dumps(row), flush=True)
                results.append(row)
                with (out / "runs.jsonl").open("a", encoding="utf8") as log:
                    print(json.dumps(row), file=log)
            measure("init")
            if planner:
                samples = [out / f"sample-{i}.txt" for i in range(1, 4)]
                for sample in samples:
                    measure("train", sample=sample)
                plans = [(LEARNED, [], "ranges.json")]
                if args.max_ranges:
                    plans.append((COMPACT, ["--max-ranges", str(args.max_ranges)], "compact.json"))
                for arm, limit, name in plans:
                    raw = sp.check_output([str(planner), str(exe), str(args.mib), *limit, *map(str, samples)],
                                          timeout=20, creationflags=sp.CREATE_NO_WINDOW)
                    plan = json.loads(raw)
                    if plan.get("sample_count") != len(samples):
                        raise RuntimeError("Planner did not use all training samples")
                    requests[arm] = worker_request(exe, identity[2], budget, plan)
                    if arm == COMPACT and len(plan["ranges"]) > args.max_ranges:
                        raise RuntimeError("Planner exceeded the range limit")
                    (out / name).write_bytes(raw)
                    print(f"{arm}: {len(plan['ranges'])} ranges, {requests[arm][1]} bytes", flush=True)
            for i in range(args.pairs):
                for mode in order(i, planner is not None, args.after_window, bool(args.max_ranges)):
                    measure(mode, group=i+1)
    finally:
        roaming.rename(out / "roaming")
        if local.exists():
            local.rename(out / "local")
    if args.pairs:
        report = summarize(results, args.pairs, planner is not None, args.after_window, bool(args.max_ranges))
        if args.max_ranges:
            report["max_ranges"] = args.max_ranges
        report["budget_bytes"] = budget
        report["exe_identity"] = identity
        (out / "summary.json").write_text(json.dumps(report, indent=2), encoding="utf8")
        for name, metric in report["metrics"].items():
            print(name, metric["median"])


if __name__ == "__main__":
    main()
