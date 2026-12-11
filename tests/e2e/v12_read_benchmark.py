#!/usr/bin/env python3
"""Read-only Windows A/B benchmark for stock Windows, V12, and competitors."""

import argparse
import ctypes
from ctypes import wintypes
import hashlib
import json
import os
from pathlib import Path
import statistics
import struct
import time


BLOCK = 64 << 10
PENDING = 997
INVALID_HANDLE = ctypes.c_void_p(-1).value


class Overlapped(ctypes.Structure):
    _fields_ = [
        ("internal", ctypes.c_size_t), ("internal_high", ctypes.c_size_t),
        ("offset", wintypes.DWORD), ("offset_high", wintypes.DWORD),
        ("event", wintypes.HANDLE),
    ]


def bind(kernel, name, result, *args):
    function = getattr(kernel, name)
    function.restype = result
    function.argtypes = args
    return function


def read_passes(file, mode, length, passes):
    kernel = ctypes.WinDLL("kernel32", use_last_error=True)
    handle, dword, pointer = wintypes.HANDLE, wintypes.DWORD, ctypes.c_void_p
    open_file = bind(kernel, "CreateFileW", handle, wintypes.LPCWSTR, dword, dword,
                     pointer, dword, dword, handle)
    create_event = bind(kernel, "CreateEventW", handle, pointer, wintypes.BOOL,
                        wintypes.BOOL, wintypes.LPCWSTR)
    close = bind(kernel, "CloseHandle", wintypes.BOOL, handle)
    read = bind(kernel, "ReadFile", wintypes.BOOL, handle, pointer, dword,
                pointer, ctypes.POINTER(Overlapped))
    result = bind(kernel, "GetOverlappedResult", wintypes.BOOL, handle,
                  ctypes.POINTER(Overlapped), ctypes.POINTER(dword), wintypes.BOOL)

    flags = 0x40000000
    share = 1
    if mode == "direct":
        flags |= 0x20000000
        share = 0
    source = open_file(str(file), 0x80000000, share, None, 3, flags, None)
    if source == INVALID_HANDLE:
        raise ctypes.WinError(ctypes.get_last_error())
    event = None
    try:
        event = create_event(None, True, False, None)
        if not event:
            raise ctypes.WinError(ctypes.get_last_error())
        allocation = ctypes.create_string_buffer(2 * BLOCK)
        aligned = (ctypes.addressof(allocation) + BLOCK - 1) & ~(BLOCK - 1)
        block = (ctypes.c_ubyte * BLOCK).from_address(aligned)
        measurements = []
        for _ in range(passes):
            digest = hashlib.sha256()
            elapsed_ns = []
            for offset in range(0, length, BLOCK):
                pending = Overlapped(0, 0, offset & 0xFFFFFFFF, offset >> 32, event)
                count = dword()
                start = time.perf_counter_ns()
                if not read(source, aligned, BLOCK, None, ctypes.byref(pending)):
                    error = ctypes.get_last_error()
                    if error != PENDING:
                        raise ctypes.WinError(error)
                if not result(source, ctypes.byref(pending), ctypes.byref(count), True):
                    raise ctypes.WinError(ctypes.get_last_error())
                elapsed_ns.append(time.perf_counter_ns() - start)
                if count.value != BLOCK:
                    raise ValueError(f"short read at offset {offset}: {count.value} bytes")
                digest.update(block)
            ordered = sorted(elapsed_ns)
            measurements.append({
                "sha256": digest.hexdigest(),
                "mib_per_s": length * 1e9 / (sum(elapsed_ns) * (1 << 20)),
                "p95_read_us": ordered[(95 * len(ordered) - 1) // 100] / 1000,
            })
        return measurements
    finally:
        if event:
            close(event)
        close(source)


def v12_stats():
    fltlib = ctypes.WinDLL("fltlib")
    kernel = ctypes.WinDLL("kernel32")
    handle, dword, pointer = wintypes.HANDLE, wintypes.DWORD, ctypes.c_void_p
    connect = bind(fltlib, "FilterConnectCommunicationPort", ctypes.c_int32,
                   wintypes.LPCWSTR, dword, pointer, wintypes.WORD,
                   pointer, ctypes.POINTER(handle))
    send = bind(fltlib, "FilterSendMessage", ctypes.c_int32, handle,
                pointer, dword, pointer, dword, ctypes.POINTER(dword))
    close = bind(kernel, "CloseHandle", wintypes.BOOL, handle)
    port = handle()
    status = connect(r"\RAMBlockCacheFltPort", 0, None, 0, None, ctypes.byref(port))
    if status < 0:
        raise OSError(f"V12 telemetry connection failed: 0x{status & 0xffffffff:08X}")
    try:
        # RB_FLT_PORT_MSG: two uint32s and the 256-byte, 8-aligned union.
        request = ctypes.create_string_buffer(264)
        reply = ctypes.create_string_buffer(264)
        received = dword()
        struct.pack_into("<I", request, 0, 1)
        status = send(port, request, len(request), reply, len(reply), ctypes.byref(received))
        if status < 0 or received.value != len(reply):
            raise OSError(f"V12 telemetry response failed: 0x{status & 0xffffffff:08X}")
        command, driver_status = struct.unpack_from("<II", reply)
        if command != 1 or driver_status != 0:
            raise OSError(f"V12 stats command failed: 0x{driver_status:08X}")
        stats = struct.unpack_from("<12Q", reply, 8)
        return {"read_requests": stats[0], "read_hits": stats[1], "read_hit_bytes": stats[11]}
    finally:
        close(port)


def compare(paths):
    rows = [json.loads(path.read_text(encoding="utf-8-sig")) for path in paths]
    first = rows[0]
    cohort = ("mode", "bytes", "block_bytes", "fixture_sha256", "passes")
    if any(any(row[k] != first[k] for k in cohort) for row in rows):
        raise ValueError("reports must use the same data, mode, size, and pass count")
    if len({row["label"] for row in rows}) != len(rows):
        raise ValueError("report labels must be unique")
    return [{
        "label": row["label"],
        "first_pass_mib_per_s": row["measurements"][0]["mib_per_s"],
        "hot_mib_per_s": statistics.median(x["mib_per_s"] for x in row["measurements"][1:]),
        "hot_p95_read_us": statistics.median(x["p95_read_us"] for x in row["measurements"][1:]),
    } for row in rows]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="command", required=True)
    acquire = commands.add_parser("run")
    acquire.add_argument("file", type=Path, help="existing, unchanged test file")
    acquire.add_argument("--label", required=True)
    acquire.add_argument("--sha256", required=True, help="known SHA-256 of the entire fixture")
    acquire.add_argument("--mode", choices=("direct", "buffered"), required=True)
    acquire.add_argument("--passes", type=int, default=6)
    acquire.add_argument("--telemetry", action="store_true", help="record V12 read counters")
    acquire.add_argument("--require-hit", action="store_true", help="require V12 hit evidence")
    comparison = commands.add_parser("compare")
    comparison.add_argument("reports", type=Path, nargs="+")
    args = parser.parse_args()
    try:
        if args.command == "compare":
            if len(args.reports) < 2:
                parser.error("provide at least two reports to compare")
            report = compare(args.reports)
        else:
            if os.name != "nt":
                parser.error("benchmark runs require Windows")
            source = args.file.resolve(strict=True)
            length = source.stat().st_size
            if not source.is_file() or length < BLOCK or length % BLOCK or args.passes < 2:
                parser.error("use a regular file aligned to 64 KiB and at least two passes")
            expected = args.sha256.lower()
            if len(expected) != 64 or any(c not in "0123456789abcdef" for c in expected):
                parser.error("--sha256 must contain exactly 64 hexadecimal digits")
            capture_stats = args.telemetry or args.require_hit
            before = v12_stats() if capture_stats else {}
            measurements = read_passes(source, args.mode, length, args.passes)
            if any(row["sha256"] != expected for row in measurements):
                raise ValueError("at least one pass returned different bytes than the source digest")
            report = {
                "label": args.label, "mode": args.mode, "bytes": length,
                "block_bytes": BLOCK, "fixture_sha256": expected, "passes": args.passes,
                "measurements": measurements,
            }
            if capture_stats:
                after = v12_stats()
                delta = {key: after[key] - value for key, value in before.items()}
                if any(value < 0 for value in delta.values()):
                    raise ValueError("V12 counters reset during measurement")
                if args.require_hit and (delta["read_hits"] <= 0 or delta["read_hit_bytes"] <= 0):
                    raise ValueError("V12 did not report any cache hits during measurement")
                report["v12_deltas"] = delta
    except (OSError, ValueError, KeyError) as error:
        parser.exit(1, f"{error}\n")
    print(json.dumps(report, indent=2))


if __name__ == "__main__":
    main()
