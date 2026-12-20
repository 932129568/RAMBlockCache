#!/usr/bin/env python3
"""Windows A/B reads of an existing or newly prepared test fixture."""

import argparse
from concurrent.futures import ThreadPoolExecutor
import ctypes
from ctypes import wintypes
import hashlib
import json
import math
import os
from pathlib import Path
import re
import statistics
import struct
import subprocess
import tempfile
from threading import Barrier
import time


BLOCK = 64 << 10
PENDING = 997
WAIT_TIMEOUT = 258
IO_TIMEOUT_MS = 15000
INVALID_HANDLE = ctypes.c_void_p(-1).value
V12_POOL_TAGS = ("RFlt", "RBs4", "RBsM", "RBsL")
FILE_STORAGE_INFO_CLASS = 16
FILE_ATTRIBUTE_TAG_INFO_CLASS = 9
FSCTL_GET_COMPRESSION = (9 << 16) | (15 << 2)
FSCTL_QUERY_ALLOCATED_RANGES = (9 << 16) | (1 << 14) | (51 << 2) | 3
SECTOR_FIELDS = ("logical_sector_bytes", "physical_atomicity_bytes",
                 "physical_performance_bytes", "effective_atomicity_bytes")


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


def wait_io(result, source, pending):
    count = wintypes.DWORD()
    if not result(source, ctypes.byref(pending), ctypes.byref(count), IO_TIMEOUT_MS, False):
        error = ctypes.get_last_error()
        if error == WAIT_TIMEOUT:
            raise TimeoutError(f"overlapped I/O did not complete in {IO_TIMEOUT_MS} ms")
        raise ctypes.WinError(error)
    return count.value


def cancel_and_drain(source, requests, cancel, drain):
    # Windows still owns the buffers and OVERLAPPEDs until completion.
    for pending in requests:
        cancel(source, ctypes.byref(pending))
    for pending in requests:
        count = wintypes.DWORD()
        drain(source, ctypes.byref(pending), ctypes.byref(count), True)


def request_control(kernel, source, event, code, request, reply, result, cancel, drain):
    handle, dword, pointer = wintypes.HANDLE, wintypes.DWORD, ctypes.c_void_p
    control = bind(kernel, "DeviceIoControl", wintypes.BOOL, handle, dword, pointer,
                   dword, pointer, dword, ctypes.POINTER(dword), ctypes.POINTER(Overlapped))
    pending = Overlapped(0, 0, 0, 0, event)
    request_size = len(request) if request is not None else 0
    if not control(source, code, request, request_size, reply, len(reply), None, ctypes.byref(pending)):
        error = ctypes.get_last_error()
        if error != PENDING:
            raise ctypes.WinError(error)
    try:
        return wait_io(result, source, pending)
    except BaseException:
        cancel_and_drain(source, (pending,), cancel, drain)
        raise


def request_bypass_io(kernel, source, event, operation, result, cancel, drain):
    # FSCTL_MANAGE_BYPASS_IO, METHOD_BUFFERED; FS_BPIO_INPUT and FS_BPIO_OUTPUT.
    code = (9 << 16) | (274 << 2)
    request = ctypes.create_string_buffer(struct.pack("<IIQQ", operation, 0, 0, 0), 24)
    reply = ctypes.create_string_buffer(352)
    count = request_control(kernel, source, event, code, request, reply, result, cancel, drain)
    if count < 28 or count > len(reply):
        raise ValueError(f"short BypassIO reply ({count} bytes)")
    reply_operation, flags, _, _, status = struct.unpack_from("<IIQQI", reply)
    if reply_operation != operation or status != 0:
        raise ValueError(f"BypassIO operation {operation} was rejected (0x{status:08X})")
    if operation == 1 and (flags & 0x7 or not flags & 0x8):
        raise ValueError(f"fully enabled BypassIO unavailable (flags 0x{flags:08X})")


def request_metadata(kernel, source, event, kind, length, result, cancel, drain):
    if kind == "compression":
        code = FSCTL_GET_COMPRESSION
        request = None
        reply = ctypes.create_string_buffer(2)
    else:
        if kind != "allocated-ranges" or not 0 < length < 1 << 63:
            raise ValueError("invalid metadata query or fixture length")
        code = FSCTL_QUERY_ALLOCATED_RANGES
        request = ctypes.create_string_buffer(struct.pack("<qq", 0, length), 16)
        reply = ctypes.create_string_buffer(16)
    count = request_control(kernel, source, event, code, request, reply, result, cancel, drain)
    if count != len(reply):
        raise ValueError(f"{kind} returned {count} bytes, expected {len(reply)}")
    if kind == "compression":
        compression_format, = struct.unpack("<H", reply)
        if compression_format not in (0, 2):
            raise ValueError(f"unexpected compression format {compression_format}")
        return {"returned_bytes": count, "compression_format": compression_format}
    offset, returned_length = struct.unpack("<qq", reply)
    if (offset, returned_length) != (0, length):
        raise ValueError("allocated-ranges did not return the full non-sparse fixture range")
    return {"returned_bytes": count, "allocated_offset": offset, "allocated_length": returned_length}


def check_fresh_handle(kernel, source, length):
    from prepare_v12_readstage_fixture import UNSUPPORTED_ATTRIBUTES

    handle, dword, pointer = wintypes.HANDLE, wintypes.DWORD, ctypes.c_void_p
    get_size = bind(kernel, "GetFileSizeEx", wintypes.BOOL, handle, ctypes.POINTER(ctypes.c_int64))
    size = ctypes.c_int64()
    if not get_size(source, ctypes.byref(size)):
        raise ctypes.WinError(ctypes.get_last_error())
    query_info = bind(kernel, "GetFileInformationByHandleEx", wintypes.BOOL,
                      handle, ctypes.c_int, pointer, dword)
    tag_info = (dword * 2)()
    if not query_info(source, FILE_ATTRIBUTE_TAG_INFO_CLASS, ctypes.byref(tag_info),
                      ctypes.sizeof(tag_info)):
        raise ctypes.WinError(ctypes.get_last_error())
    get_volume_info = bind(kernel, "GetVolumeInformationByHandleW", wintypes.BOOL, handle,
                           wintypes.LPWSTR, dword, ctypes.POINTER(dword), ctypes.POINTER(dword),
                           ctypes.POINTER(dword), wintypes.LPWSTR, dword)
    filesystem = ctypes.create_unicode_buffer(32)
    if not get_volume_info(source, None, 0, None, None, None, filesystem, len(filesystem)):
        raise ctypes.WinError(ctypes.get_last_error())
    if size.value != length or tag_info[0] & (UNSUPPORTED_ATTRIBUTES | 0x10) or filesystem.value != "NTFS":
        raise ValueError("the fresh fixture is not a normal NTFS file of the expected length")


def read_passes(
    file, mode, length, passes, bypass_io=None, block_bytes=BLOCK, queue_depth=1,
    observe_pass=None, storage_geometry=None, workers=1, *,
    metadata_query=None, metadata_query_after=1, metadata_result=None, fresh_fixture=None,
):
    if metadata_query and (mode != "direct" or bypass_io or not 1 <= metadata_query_after < passes):
        raise ValueError("metadata query requires direct mode, no BypassIO and a pass before the last")
    if fresh_fixture is not None and (mode != "direct" or len(fresh_fixture[1]) != length):
        raise ValueError("fresh fixture bytes require direct reads of the expected length")
    kernel = ctypes.WinDLL("kernel32", use_last_error=True)
    handle, dword, pointer = wintypes.HANDLE, wintypes.DWORD, ctypes.c_void_p
    open_file = bind(kernel, "CreateFileW", handle, wintypes.LPCWSTR, dword, dword,
                     pointer, dword, dword, handle)
    create_event = bind(kernel, "CreateEventW", handle, pointer, wintypes.BOOL,
                        wintypes.BOOL, wintypes.LPCWSTR)
    close = bind(kernel, "CloseHandle", wintypes.BOOL, handle)
    read = bind(kernel, "ReadFile", wintypes.BOOL, handle, pointer, dword,
                pointer, ctypes.POINTER(Overlapped))
    result = bind(kernel, "GetOverlappedResultEx", wintypes.BOOL, handle,
                  ctypes.POINTER(Overlapped), ctypes.POINTER(dword), dword, wintypes.BOOL)
    drain = bind(kernel, "GetOverlappedResult", wintypes.BOOL, handle,
                 ctypes.POINTER(Overlapped), ctypes.POINTER(dword), wintypes.BOOL)
    cancel = bind(kernel, "CancelIoEx", wintypes.BOOL, handle, ctypes.POINTER(Overlapped))

    flags = 0x40000000
    share = 1
    if mode == "direct":
        flags |= 0x20000000
        share = 0
    filename = str(file)
    if fresh_fixture is not None:
        writer, data = fresh_fixture
        writer.fixture(file, data, verify_path=False)
    source = open_file(filename, 0x80000000, share, None, 3, flags, None)
    if source == INVALID_HANDLE:
        raise ctypes.WinError(ctypes.get_last_error())
    slots = []
    try:
        if fresh_fixture is not None:
            check_fresh_handle(kernel, source, length)
        if mode == "direct" and storage_geometry is not None:
            query_info = bind(kernel, "GetFileInformationByHandleEx", wintypes.BOOL,
                              handle, ctypes.c_int, pointer, dword)
            sectors = (wintypes.ULONG * 7)()
            if query_info(source, FILE_STORAGE_INFO_CLASS, ctypes.byref(sectors), ctypes.sizeof(sectors)):
                storage_geometry.update(zip(SECTOR_FIELDS, sectors))
                logical = storage_geometry["logical_sector_bytes"]
                if logical and block_bytes % logical:
                    raise ValueError(f"block size {block_bytes} is not a multiple of the {logical}-byte logical sector")
        for _ in range(queue_depth * workers):
            allocation = ctypes.create_string_buffer(block_bytes + BLOCK - 1)
            aligned = (ctypes.addressof(allocation) + BLOCK - 1) & ~(BLOCK - 1)
            block = (ctypes.c_ubyte * block_bytes).from_address(aligned)
            event = create_event(None, True, False, None)
            if not event:
                raise ctypes.WinError(ctypes.get_last_error())
            slots.append((allocation, aligned, block, event))
        if bypass_io:
            request_bypass_io(kernel, source, slots[0][3], 3, result, cancel, drain)
        if bypass_io == "enable":
            request_bypass_io(kernel, source, slots[0][3], 1, result, cancel, drain)

        def after_pass(index):
            if observe_pass is not None:
                observe_pass(index)
            if metadata_query and index == metadata_query_after:
                details = request_metadata(kernel, source, slots[0][3], metadata_query, length,
                                           result, cancel, drain)
                if metadata_result is not None:
                    metadata_result.update(kind=metadata_query, after_pass=index, **details)

        def read_one(worker_slots, gate=None):
            if gate is not None:
                gate.wait()
            digest = hashlib.sha256()
            elapsed_ns = []
            read_ns = 0
            batch_size = queue_depth * block_bytes
            for batch_offset in range(0, length, batch_size):
                offsets = range(batch_offset, min(length, batch_offset + batch_size), block_bytes)
                outstanding = {}
                start_batch = time.perf_counter_ns()
                try:
                    for offset, (_, aligned, _, event) in zip(offsets, worker_slots):
                        pending = Overlapped(0, 0, offset & 0xFFFFFFFF, offset >> 32, event)
                        start = time.perf_counter_ns()
                        outstanding[offset] = (pending, start)
                        if not read(source, aligned, block_bytes, None, ctypes.byref(pending)):
                            error = ctypes.get_last_error()
                            if error != PENDING:
                                del outstanding[offset]
                                raise ctypes.WinError(error)
                    for offset in offsets:
                        pending, start = outstanding[offset]
                        count = wait_io(result, source, pending)
                        del outstanding[offset]
                        elapsed_ns.append(time.perf_counter_ns() - start)
                        if count != block_bytes:
                            raise ValueError(f"short read at offset {offset}: {count} bytes")
                    read_ns += time.perf_counter_ns() - start_batch
                finally:
                    if outstanding:
                        requests = tuple(pending for pending, _ in outstanding.values())
                        cancel_and_drain(source, requests, cancel, drain)
                for _, (_, _, block, _) in zip(offsets, worker_slots):
                    digest.update(block)
            return digest.hexdigest(), elapsed_ns, read_ns

        measurements = []
        if workers == 1:
            for _ in range(passes):
                digest, elapsed_ns, read_ns = read_one(slots)
                timed_ns = sum(elapsed_ns) if queue_depth == 1 else read_ns
                measurements.append(measurement(digest, length, timed_ns, elapsed_ns))
                after_pass(len(measurements))
            return measurements

        # All workers use the same admitted file object. Each owns an independent
        # set of aligned buffers and OVERLAPPED events for the entire run.
        with ThreadPoolExecutor(max_workers=workers) as pool:
            for _ in range(passes):
                starts = []
                gate = Barrier(workers + 1, action=lambda: starts.append(time.perf_counter_ns()), timeout=10)
                futures = [
                    pool.submit(read_one, slots[i * queue_depth:(i + 1) * queue_depth], gate)
                    for i in range(workers)
                ]
                gate.wait()
                results = [future.result() for future in futures]
                timed_ns = time.perf_counter_ns() - starts[0]
                digests = [digest for digest, _, _ in results]
                if len(set(digests)) != 1:
                    raise ValueError("concurrent readers observed different fixture bytes")
                latencies = [latency for _, samples, _ in results for latency in samples]
                row = measurement(digests[0], length * workers, timed_ns, latencies)
                row["worker_sha256"] = digests
                measurements.append(row)
                after_pass(len(measurements))
        return measurements
    finally:
        for _, _, _, event in slots:
            close(event)
        close(source)


def measurement(digest, bytes_read, timed_ns, elapsed_ns):
    ordered = sorted(elapsed_ns)
    return {
        "sha256": digest,
        "timed_ns": timed_ns,
        "mib_per_s": bytes_read * 1e9 / (timed_ns * (1 << 20)),
        "p95_read_us": ordered[(95 * len(ordered) - 1) // 100] / 1000,
    }


def read_v12_snapshot(command, keys, *, lab_v13=False):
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
    name = r"\RAMBlockCacheV13FltPort" if lab_v13 else r"\RAMBlockCacheFltPort"
    status = connect(name, 0, None, 0, None, ctypes.byref(port))
    if status < 0:
        raise OSError(f"V12 telemetry connection failed: 0x{status & 0xffffffff:08X}")
    try:
        # RB_FLT_PORT_MSG: two uint32s and the 256-byte, 8-aligned union.
        request = ctypes.create_string_buffer(264)
        reply = ctypes.create_string_buffer(264)
        received = dword()
        struct.pack_into("<I", request, 0, command)
        status = send(port, request, len(request), reply, len(reply), ctypes.byref(received))
        if status < 0 or received.value != len(reply):
            raise OSError(f"V12 telemetry response failed: 0x{status & 0xffffffff:08X}")
        reply_command, driver_status = struct.unpack_from("<II", reply)
        if reply_command != command or driver_status != 0:
            raise OSError(f"V12 telemetry command {command} failed: 0x{driver_status:08X}")
        return dict(zip(keys, struct.unpack_from(f"<{len(keys)}Q", reply, 8)))
    finally:
        close(port)


def v12_stats():
    stats = read_v12_snapshot(1, ("read_requests", "read_hits", "fast_io_hits",
        "write_requests", "dirty_bytes", "cache_bytes", "l2_hits", "l2_promotes",
        "prefetch", "vdl_passthroughs", "low_mem_trims", "read_hit_bytes"))
    return {key: stats[key] for key in ("read_requests", "read_hits", "read_hit_bytes")}


def v12_admission():
    return read_v12_snapshot(7, (
        "open_options", "open_sections", "open_filesystem", "open_name",
        "open_metadata", "open_capacity", "open_allocation", "open_context", "open_admitted",
        "read_flags", "read_range", "read_context", "read_stream", "read_buffer",
        "open_basic", "open_attributes", "open_standard", "open_file_state",
        "open_alignment", "open_volume", "read_no_full_block",
        "open_section_pointers_missing", "open_data_section", "open_image_section",
    ))


def read_pool_snapshot(poolmon):
    with tempfile.TemporaryDirectory(prefix="rbc-poolmon-") as tmp:
        output = Path(tmp) / "pools.txt"
        process = subprocess.run(
            [str(poolmon), "/p", "/n", str(output)], capture_output=True, timeout=10,
        )
        if process.returncode != 0 or not output.is_file():
            raise OSError(f"PoolMon snapshot failed (exit {process.returncode})")
        snapshot = output.read_text(encoding="ascii", errors="replace")
    if not re.search(r"(?m)^\s*Tag\s+Type\s+Allocs\s+Frees\s+Diff\s+Bytes\s+Per Alloc\s*$", snapshot):
        raise ValueError("PoolMon output has no recognized snapshot header")
    rows = {}
    for line in snapshot.splitlines():
        fields = line.split()
        if len(fields) < 2 or fields[0] not in V12_POOL_TAGS or fields[1] != "Nonp":
            continue
        if len(fields) != 7 or fields[0] in rows:
            raise ValueError(f"Unexpected PoolMon record for {fields[0]}")
        rows[fields[0]] = dict(zip(
            ("allocations", "frees", "outstanding", "bytes", "bytes_per_allocation"),
            map(int, fields[2:]),
        ))
    return {"tags": rows, "tagged_nonpaged_bytes": sum(row["bytes"] for row in rows.values())}


def validate_deltas(label, field, counters):
    # Deltas are differences of monotonic uint64 snapshots. A reset invalidates the trial.
    if (not isinstance(counters, dict) or not counters
            or any(type(n) is not int or not 0 <= n < (1 << 64) for n in counters.values())):
        raise ValueError(f"{label}: invalid {field} or counter reset")


def summarize_trial(row):
    if "require_hit_error" in row:
        raise ValueError(f"{row['label']}: {row['require_hit_error']}")
    measurements = row["measurements"]
    if row["passes"] < 2 or len(measurements) != row["passes"]:
        raise ValueError(f"{row['label']}: incomplete measurements")
    expected = row["fixture_sha256"]
    workers = row.get("workers", 1)
    durations = []
    if type(workers) is not int or workers < 1 or not re.fullmatch("[a-f0-9]{64}", expected):
        raise ValueError(f"{row['label']}: invalid worker count or fixture digest")
    for sample in measurements:
        if sample["sha256"] != expected or (workers > 1 and sample.get("worker_sha256") != [expected] * workers):
            raise ValueError(f"{row['label']}: pass digest does not match the fixture")
        throughput, latency = sample["mib_per_s"], sample["p95_read_us"]
        if (type(throughput) not in (int, float) or type(latency) not in (int, float)
                or not math.isfinite(throughput) or throughput <= 0 or not math.isfinite(latency) or latency < 0):
            raise ValueError(f"{row['label']}: invalid timing")
        if "bytes" in row:
            if type(row["bytes"]) is not int or row["bytes"] <= 0:
                raise ValueError(f"{row['label']}: invalid fixture length")
            # Older reports recorded full-precision throughput but no timer value.
            derived = row["bytes"] * workers * 1e9 / ((1 << 20) * throughput)
            if "timed_ns" in sample:
                ticks = sample["timed_ns"]
                if type(ticks) is not int or ticks <= 0 or not math.isclose(ticks, derived, abs_tol=0.5):
                    raise ValueError(f"{row['label']}: inconsistent timer and throughput")
            # Every observed request lies inside its timed batch or worker interval.
            # Allow half a nanosecond for floating-point conversion in legacy reports.
            duration_ns = sample.get("timed_ns", derived)
            if not math.isfinite(duration_ns) or latency * 1000 > duration_ns + 0.5:
                raise ValueError(f"{row['label']}: invalid pass duration or read latency")
            durations.append(duration_ns / 1e6)
    summary = {
        "label": row["label"],
        "first_pass_mib_per_s": measurements[0]["mib_per_s"],
        "hot_mib_per_s": statistics.median(x["mib_per_s"] for x in measurements[1:]),
        "hot_p95_read_us": statistics.median(x["p95_read_us"] for x in measurements[1:]),
    }
    if durations:
        summary["measurement"] = row.get("measurement", "serial_io")
        summary["first_pass_timed_ms"] = durations[0]
        summary["hot_median_timed_ms"] = statistics.median(durations[1:])
        summary["hot_max_timed_ms"] = max(durations[1:])
    if "metadata_query" in row:
        summary["metadata_query"] = row["metadata_query"]
    for key in ("v12_deltas", "admission_deltas", "v12_before_query_deltas", "v12_after_query_deltas"):
        if key in row:
            validate_deltas(row["label"], key, row[key])
            summary[key] = row[key]
    if "pool_samples" in row:
        samples = row["pool_samples"]
        expected_phases = ["before_open", *(["after_pass"] * row["passes"]), "after_close"]
        if [sample["phase"] for sample in samples] != expected_phases:
            raise ValueError("pool samples must cover open, every pass and close")
        during = [sample["tagged_nonpaged_bytes"] for sample in samples[1:-1]]
        first = samples[0]["tagged_nonpaged_bytes"]
        summary["nonpaged_pool"] = {
            "before_open_bytes": first,
            "median_observed_after_pass_bytes": statistics.median(during),
            "max_observed_after_pass_bytes": max(during),
            "after_close_bytes": samples[-1]["tagged_nonpaged_bytes"],
            "after_close_delta_bytes": samples[-1]["tagged_nonpaged_bytes"] - first,
            "observed_tags": sorted({tag for sample in samples for tag in sample["tags"]}),
        }
    return summary


def compare(paths):
    rows = [json.loads(path.read_text(encoding="utf-8-sig")) for path in paths]
    first = rows[0]
    cohort = ("mode", "bytes", "block_bytes", "fixture_sha256", "passes")
    optional_cohort = {
        "queue_depth": 1, "workers": 1, "bypass_io": None, "measurement": "serial_io", "pool_sampling": None,
        "metadata_query": None, "fixture_acquisition": "existing",
    }
    if any(
        any(row[k] != first[k] for k in cohort)
        or any(row.get(k, default) != first.get(k, default) for k, default in optional_cohort.items())
        for row in rows
    ):
        raise ValueError("reports must use the same data, mode, geometry, pass count and timing method")
    sector_sizes = {
        tuple(row["storage_geometry"][field] for field in SECTOR_FIELDS) if "storage_geometry" in row else None
        for row in rows
    }
    if len(sector_sizes) > 1:
        raise ValueError("direct reports must use the same storage sector sizes")
    if len({row["label"] for row in rows}) != len(rows):
        raise ValueError("report labels must be unique")
    return [summarize_trial(row) for row in rows]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="command", required=True)
    acquire = commands.add_parser("run")
    acquire.add_argument("file", type=Path,
                         help="existing test file, or new destination with --fresh-from")
    acquire.add_argument("--fresh-from", type=Path,
                         help="prepare a fresh direct-written fixture from a known 512 KiB reference")
    acquire.add_argument("--label", required=True)
    acquire.add_argument("--sha256", required=True, help="known SHA-256 of the entire fixture")
    acquire.add_argument("--mode", choices=("direct", "buffered"), required=True)
    acquire.add_argument("--passes", type=int, default=6)
    geometry = acquire.add_mutually_exclusive_group()
    geometry.add_argument("--block-kib", type=int, choices=(4, 16, 64), default=64)
    geometry.add_argument("--block-bytes", type=int, help="explicit request length, up to 65536 bytes")
    acquire.add_argument("--queue-depth", type=int, default=1, help="reads submitted per batch (1–32)")
    acquire.add_argument("--workers", type=int, default=1, help="concurrent readers sharing one handle (1–8)")
    acquire.add_argument("--poolmon", type=Path, help="snapshot V12 nonpaged pool tags outside timed reads")
    acquire.add_argument("--telemetry", action="store_true", help="record V12 read counters")
    acquire.add_argument("--admission", action="store_true", help="record V12 admission checks")
    control = acquire.add_mutually_exclusive_group()
    control.add_argument("--bypass-io", choices=("query", "enable"),
                         help="negotiate BypassIO on the direct-read handle")
    control.add_argument("--metadata-query", choices=("compression", "allocated-ranges"),
                         help="query metadata on the direct-read handle between passes")
    acquire.add_argument("--metadata-query-after", type=int,
                         help="issue the metadata query after this pass (default: 1)")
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
            expected = args.sha256.lower()
            if len(expected) != 64 or any(c not in "0123456789abcdef" for c in expected):
                parser.error("--sha256 must contain exactly 64 hexadecimal digits")
            fresh_fixture = None
            if args.fresh_from is None:
                source = args.file.resolve(strict=True)
                length = source.stat().st_size
                if not source.is_file():
                    parser.error("use a regular file")
            else:
                from prepare_v12_readstage_fixture import DirectWriter, read_source

                if args.mode != "direct":
                    parser.error("--fresh-from requires direct reads")
                parent = args.file.parent.resolve(strict=True)
                name = args.file.name
                if not parent.is_dir() or not re.fullmatch(r"[A-Za-z]:", parent.drive) or ":" in name:
                    parser.error("--fresh-from requires a new ordinary path on a local drive")
                source = parent / name
                if not name or source.is_symlink() or source.exists():
                    parser.error("--fresh-from requires a nonexistent destination")
                reference = args.fresh_from.resolve(strict=True)
                if not reference.is_file():
                    parser.error("--fresh-from requires a regular reference file")
                data = read_source(reference, expected)
                length = len(data)
                fresh_fixture = (DirectWriter(write_extent=length), data)
            block_bytes = args.block_kib << 10 if args.block_bytes is None else args.block_bytes
            if not 1 <= block_bytes <= BLOCK:
                parser.error("read block size must be 1–65536 bytes")
            if length < block_bytes or length % block_bytes or args.passes < 2:
                parser.error("use a regular file aligned to the read block size and at least two passes")
            if not 1 <= args.queue_depth <= 32 or args.queue_depth > length // block_bytes:
                parser.error("queue depth must be 1–32 and fit within the fixture")
            if not 1 <= args.workers <= 8 or args.workers * args.queue_depth > 64:
                parser.error("use 1–8 workers and at most 64 total in-flight reads")
            if args.bypass_io and args.mode != "direct":
                parser.error("--bypass-io requires direct mode")
            metadata_query_after = 1 if args.metadata_query_after is None else args.metadata_query_after
            if args.metadata_query and (args.mode != "direct" or not 1 <= metadata_query_after < args.passes):
                parser.error("--metadata-query requires direct mode and a query pass before the last pass")
            if args.metadata_query_after is not None and not args.metadata_query:
                parser.error("--metadata-query-after requires --metadata-query")
            capture_stats = args.telemetry or args.require_hit
            before = v12_stats() if capture_stats else {}
            admission_before = v12_admission() if args.admission else {}
            pool_samples = []
            query_boundary = {}
            if args.poolmon:
                poolmon = args.poolmon.resolve(strict=True)

                def sample(phase, pass_index=None):
                    pool_samples.append({
                        "phase": phase, "pass": pass_index, **read_pool_snapshot(poolmon),
                    })

                sample("before_open")

            def observe_pass(index):
                if args.poolmon:
                    sample("after_pass", index)
                if capture_stats and args.metadata_query and index == metadata_query_after:
                    query_boundary.update(v12_stats())

            storage_geometry = {}
            metadata_result = {}
            measurements = read_passes(
                source, args.mode, length, args.passes, args.bypass_io, block_bytes, args.queue_depth,
                observe_pass if args.poolmon or (capture_stats and args.metadata_query) else None,
                storage_geometry, args.workers, metadata_query=args.metadata_query,
                metadata_query_after=metadata_query_after, metadata_result=metadata_result,
                fresh_fixture=fresh_fixture,
            )
            if any(row["sha256"] != expected for row in measurements):
                raise ValueError("at least one pass returned different bytes than the source digest")
            report = {
                "label": args.label, "mode": args.mode, "bytes": length,
                "block_bytes": block_bytes, "fixture_sha256": expected, "passes": args.passes,
                "fixture_acquisition": "same_process_direct_write" if fresh_fixture else "existing",
                "queue_depth": args.queue_depth,
                "workers": args.workers,
                "measurement": (
                    "concurrent_io_and_digest_wall_time" if args.workers > 1
                    else "serial_io" if args.queue_depth == 1
                    else "batch_io_fifo_observed_latency"
                ),
                "measurements": measurements,
            }
            if args.bypass_io:
                report["bypass_io"] = args.bypass_io
            if metadata_result:
                report["metadata_query"] = metadata_result
            if storage_geometry:
                report["storage_geometry"] = storage_geometry
            if args.poolmon:
                sample("after_close")
                report["pool_sampling"] = "poolmon_nonpaged_lifecycle"
                report["pool_samples"] = pool_samples
            hit_failure = None
            if capture_stats:
                after = v12_stats()
                delta = {key: after[key] - value for key, value in before.items()}
                hit_evidence = delta
                if query_boundary:
                    before_query = {key: query_boundary[key] - value for key, value in before.items()}
                    after_query = {key: after[key] - value for key, value in query_boundary.items()}
                    if any(value < 0 for value in (*before_query.values(), *after_query.values())):
                        raise ValueError("V12 counters reset around the metadata query")
                    report["v12_before_query_deltas"] = before_query
                    report["v12_after_query_deltas"] = after_query
                    hit_evidence = after_query
                if any(value < 0 for value in delta.values()):
                    raise ValueError("V12 counters reset during measurement")
                if args.require_hit and (hit_evidence["read_hits"] <= 0 or hit_evidence["read_hit_bytes"] <= 0):
                    phase = "after the metadata query" if query_boundary else "during measurement"
                    hit_failure = f"V12 did not report any cache hits {phase}"
                report["v12_deltas"] = delta
            if args.admission:
                after = v12_admission()
                report["admission_deltas"] = {key: after[key] - value
                                              for key, value in admission_before.items()}
                validate_deltas(args.label, "admission_deltas", report["admission_deltas"])
            if hit_failure:
                report["require_hit_error"] = hit_failure
                print(json.dumps(report, indent=2))
                parser.exit(1, f"{hit_failure}\n")
    except (OSError, ValueError, KeyError, RuntimeError, subprocess.TimeoutExpired) as error:
        parser.exit(1, f"{error}\n")
    print(json.dumps(report, indent=2))


if __name__ == "__main__":
    main()
