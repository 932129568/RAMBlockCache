#!/usr/bin/env python3
"""Prefetch named files through Windows before a known application workload."""

import argparse
from contextlib import ExitStack
import ctypes
from ctypes import wintypes
import json
import mmap
import os
from pathlib import Path
import stat
import subprocess
import sys
import time


MAX_VIEW_SPAN = 64 << 20
BUFFERED_READ_SIZE = 256 << 10
ALLOCATED_RANGE_BATCH = 64
FSCTL_QUERY_ALLOCATED_RANGES = 0x940CF
ERROR_HANDLE_EOF = 38
ERROR_MORE_DATA = 234


class MemoryRange(ctypes.Structure):
    _fields_ = [("address", ctypes.c_void_p), ("length", ctypes.c_size_t)]


class AllocatedRange(ctypes.Structure):
    _fields_ = [("offset", ctypes.c_int64), ("length", ctypes.c_int64)]


class PrefetchError(OSError):
    def __init__(self, error, files):
        super().__init__(str(error))
        self.files = files


class WindowsPrefetch:
    def __init__(self):
        kernel = ctypes.WinDLL("kernel32", use_last_error=True)
        handle, dword, pointer = wintypes.HANDLE, wintypes.DWORD, ctypes.c_void_p

        def bind(name, result, *args):
            function = getattr(kernel, name)
            function.restype = result
            function.argtypes = args
            return function

        self.create_mapping = bind("CreateFileMappingW", handle, handle, pointer,
                                   dword, dword, dword, wintypes.LPCWSTR)
        self.map_view = bind("MapViewOfFile", pointer, handle, dword, dword,
                             dword, ctypes.c_size_t)
        self.unmap = bind("UnmapViewOfFile", wintypes.BOOL, pointer)
        self.close = bind("CloseHandle", wintypes.BOOL, handle)
        self.current_process = bind("GetCurrentProcess", handle)
        self.prefetch = bind("PrefetchVirtualMemory", wintypes.BOOL, handle,
                             ctypes.c_size_t, ctypes.POINTER(MemoryRange), wintypes.ULONG)
        self.device_control = bind("DeviceIoControl", wintypes.BOOL, handle, dword,
                                   pointer, dword, pointer, dword,
                                   ctypes.POINTER(dword), pointer)

    def file(self, path, budget):
        return self.file_ranges(path, None, budget)

    def file_ranges(self, path, ranges, budget, expected_size=None):
        results = self._prefetch_files([(path, ranges, expected_size)], budget)
        return results[0]["requested_bytes"] + results[0]["buffered_bytes"] if results else 0

    def files(self, paths, budget, first_ranges=None, first_size=None):
        requests = (
            (path, first_ranges, first_size) if index == 0 else (path, None, None)
            for index, path in enumerate(paths)
        )
        return self._prefetch_files(requests, budget)

    def _prefetch_files(self, requests, budget):
        """Keep the views alive until the shared prefetch call returns."""
        files = []
        spans = []
        prepared = []
        try:
            with ExitStack() as views:
                for path, ranges, expected_size in requests:
                    if budget <= 0:
                        break
                    report = {"path": str(path), "requested_bytes": 0,
                              "buffered_bytes": 0, "mapped_views": 0}
                    files.append(report)
                    try:
                        requested = self._prefetch_file(
                            path, ranges, expected_size, budget, views, spans, report)
                    except OSError as error:
                        raise OSError(f"{path}: {error}") from error
                    budget -= requested + report["buffered_bytes"]
                    prepared.append((report, requested))
                if spans:
                    entries = (MemoryRange * len(spans))(*spans)
                    process = self.current_process()
                    for report, requested in prepared:
                        report["requested_bytes"] = requested
                    if not self.prefetch(process, len(entries), entries, 0):
                        raise ctypes.WinError(ctypes.get_last_error())
        except OSError as error:
            raise PrefetchError(error, files) from error
        return files

    def _prefetch_file(self, path, ranges, expected_size, budget, views, spans, report):
        import msvcrt

        # Disable Python read-ahead. The Windows handle still uses ordinary cached I/O.
        with path.open("rb", buffering=0) as source:
            info = os.fstat(source.fileno())
            size = info.st_size
            if expected_size is not None and size != expected_size:
                raise ValueError(f"{path}: range plan requires a file of {expected_size} bytes")
            selections = [(0, size)] if ranges is None and size else sorted(ranges or ())
            previous_end = 0
            for offset, length in selections:
                if offset < previous_end or length <= 0 or offset + length > size:
                    raise ValueError("file ranges must be positive, disjoint and within the file")
                previous_end = offset + length
            if not selections:
                return 0
            handle = msvcrt.get_osfhandle(source.fileno())
            attributes = info.st_file_attributes
            sparse = bool(attributes & stat.FILE_ATTRIBUTE_SPARSE_FILE)
            if sparse or attributes & stat.FILE_ATTRIBUTE_COMPRESSED:
                self._read_ranges(source, handle, selections, budget, sparse, report)
                return 0
            requested, mapped = self._map_ranges(handle, selections, budget, views, spans)
            report["mapped_views"] = mapped
            return requested

    def _allocated_ranges(self, handle, offset, length):
        end = offset + length
        capacity = (AllocatedRange * ALLOCATED_RANGE_BATCH)()
        entry_size = ctypes.sizeof(AllocatedRange)
        while offset < end:
            query = AllocatedRange(offset, end - offset)
            received = wintypes.DWORD()
            success = self.device_control(
                handle, FSCTL_QUERY_ALLOCATED_RANGES, ctypes.byref(query), entry_size,
                capacity, ctypes.sizeof(capacity), ctypes.byref(received), None)
            if not success:
                error = ctypes.get_last_error()
                if error == ERROR_HANDLE_EOF and not received.value:
                    return
                if error != ERROR_MORE_DATA:
                    raise ctypes.WinError(error)
            if received.value > ctypes.sizeof(capacity) or received.value % entry_size:
                raise OSError("allocated-range query returned an invalid byte count")

            cursor = offset
            for index in range(received.value // entry_size):
                item = capacity[index]
                if item.offset < 0 or item.length <= 0:
                    raise OSError("allocated-range query returned an invalid extent")
                # The filesystem can return allocation boundaries outside the query.
                first = max(cursor, item.offset)
                last = min(end, item.offset + item.length)
                if first < last:
                    cursor = last
                    yield first, last - first
            if success:
                return
            if cursor <= offset:
                raise OSError("allocated-range query did not advance after ERROR_MORE_DATA")
            offset = cursor

    def _read_ranges(self, source, handle, selections, budget, sparse, report):
        for offset, length in selections:
            allocations = self._allocated_ranges(handle, offset, length) if sparse else ((offset, length),)
            for start, available in allocations:
                remaining = min(available, budget - report["buffered_bytes"])
                source.seek(start)
                while remaining:
                    try:
                        count = len(source.read(min(remaining, BUFFERED_READ_SIZE)))
                    except OSError as error:
                        if getattr(error, "winerror", None) == ERROR_HANDLE_EOF:
                            return
                        raise
                    if not count:
                        return
                    remaining -= count
                    report["buffered_bytes"] += count
                if report["buffered_bytes"] == budget:
                    return

    def _map_ranges(self, handle, selections, budget, views, spans):
        mapping = self.create_mapping(handle, None, 0x02, 0, 0, None)
        if not mapping:
            raise ctypes.WinError(ctypes.get_last_error())
        requested = 0
        mapped = 0
        group = []
        granularity = mmap.ALLOCATIONGRANULARITY
        try:
            for offset, length in selections:
                length = min(length, budget - requested)
                if not length:
                    break
                while length:
                    if group and offset + length - view_offset > MAX_VIEW_SPAN:
                        self._append_view(mapping, view_offset, group, views, spans)
                        mapped += 1
                        group = []
                    if not group:
                        view_offset = offset - offset % granularity
                    span = min(length, MAX_VIEW_SPAN - (offset - view_offset))
                    group.append((offset, span))
                    requested += span
                    offset += span
                    length -= span
            if group:
                self._append_view(mapping, view_offset, group, views, spans)
                mapped += 1
        finally:
            self.close(mapping)
        return requested, mapped

    def _append_view(self, mapping, view_offset, group, views, spans):
        last_offset, last_length = group[-1]
        view_length = last_offset + last_length - view_offset
        file_map_read = 0x04
        address = self.map_view(mapping, file_map_read, view_offset >> 32,
                                view_offset & 0xFFFFFFFF, view_length)
        if not address:
            raise ctypes.WinError(ctypes.get_last_error())
        views.callback(self.unmap, address)
        # Mapping covers holes between ranges; only the measured spans are prefetched.
        spans.extend(MemoryRange(address + offset - view_offset, length) for offset, length in group)


def load_range_plan(path):
    plan = json.loads(path.read_text(encoding="utf-8-sig"))
    if not isinstance(plan, dict):
        raise ValueError("a range plan must be a JSON object")
    size = plan.get("pack_length", plan.get("source_pack_bytes"))
    ranges = plan.get("ranges", plan.get("candidate_ranges"))
    pack = plan.get("pack")
    if pack is not None and not isinstance(pack, str):
        raise ValueError("a range plan pack name must be a string")
    if type(size) is not int or size <= 0 or not isinstance(ranges, list) or not ranges:
        raise ValueError("a range plan requires the pack size and nonempty byte ranges")
    if not all(isinstance(entry, list) and len(entry) == 2
               and all(type(value) is int for value in entry) for entry in ranges):
        raise ValueError("each candidate range must contain an integer offset and length")
    return pack, size, ranges


def write_report(report, path, stream):
    output = json.dumps(report, indent=2)
    if path is None:
        print(output, file=stream)
        return True
    try:
        with path.open("x", encoding="utf-8") as target:
            print(output, file=target)
    except OSError as error:
        print(f"could not write JSON report to {path}: {error}", file=sys.stderr)
        return False
    return True


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("files", nargs="+", type=Path, help="files the application will read")
    parser.add_argument("--budget-mib", type=int, default=16, help="total MiB to request (default: 16)")
    parser.add_argument("--range-plan", type=Path, help="measured Git pack ranges for the first input file")
    parser.add_argument("--run", nargs=argparse.REMAINDER, metavar="COMMAND",
                        help="launch a program after prefetch and write timing JSON to stderr")
    parser.add_argument("--no-prefetch", action="store_true",
                        help="run the same command without prefetching for comparison")
    parser.add_argument("--report-json", type=Path,
                        help="write the JSON report to a new file instead of the console")
    arguments = sys.argv[1:]
    options_end = arguments.index("--") if "--" in arguments else len(arguments)
    command = None
    if "--run" in arguments[:options_end]:
        run_at = arguments.index("--run")
        # The child may use -- for its own argument handling.
        command = arguments[run_at + 1:]
        arguments = arguments[:run_at]
    args = parser.parse_args(arguments)
    if os.name != "nt":
        parser.error("application prefetch requires Windows")
    if args.budget_mib <= 0:
        parser.error("--budget-mib must be positive")
    if command is None:
        command = args.run
    if command and command[0] == "--":
        command = command[1:]
    if command == []:
        parser.error("--run requires a command")
    if args.no_prefetch and command is None:
        parser.error("--no-prefetch requires --run")
    paths = list(dict.fromkeys(path.resolve() for path in args.files))
    for path in paths:
        if not path.is_file():
            parser.error(f"expected a regular file: {path}")
    report_path = args.report_json
    if report_path is not None:
        report_path = report_path.resolve()
        if report_path in paths or (args.range_plan and report_path == args.range_plan.resolve()):
            parser.error("--report-json must differ from all input files and the range plan")
        if report_path.exists() or not report_path.parent.is_dir():
            parser.error("--report-json requires a new file in an existing directory")

    budget = args.budget_mib * 1024 * 1024
    start = time.perf_counter()
    prefetch_error = None
    try:
        if args.no_prefetch:
            files = []
        else:
            windows = WindowsPrefetch()
            if args.range_plan:
                pack, size, ranges = load_range_plan(args.range_plan)
                if pack is not None and paths[0].name != pack:
                    parser.error(f"--range-plan requires {pack} as the first input file")
                files = windows.files(paths, budget, ranges, size)
            else:
                files = windows.files(paths, budget)
    except ValueError as error:
        parser.exit(1, f"{error}\n")
    except OSError as error:
        if command is None:
            parser.exit(1, f"{error}\n")
        prefetch_error = str(error)
        files = error.files if isinstance(error, PrefetchError) else []
    requested = sum(file["requested_bytes"] for file in files)
    buffered = sum(file["buffered_bytes"] for file in files)
    application_start = time.perf_counter()
    report = {"requested_bytes": requested, "buffered_bytes": buffered, "budget_bytes": budget,
              "elapsed_ms": (application_start - start) * 1000, "files": files}
    if command is None:
        return 0 if write_report(report, report_path, sys.stdout) else 1
    if prefetch_error is not None:
        report["prefetch_error"] = prefetch_error
    report["prefetch_enabled"] = not args.no_prefetch
    try:
        application = subprocess.run(command, check=False)
    except OSError as error:
        parser.exit(1, f"{command[0]}: {error}\n")
    finish = time.perf_counter()
    report["application"] = {
        "exit_code": application.returncode,
        "elapsed_ms": (finish - application_start) * 1000,
        "total_ms": (finish - start) * 1000,
    }
    write_report(report, report_path, sys.stderr)
    return application.returncode


if __name__ == "__main__":
    sys.exit(main())
