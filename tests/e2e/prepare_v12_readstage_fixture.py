#!/usr/bin/env python3
"""Prepare fresh NTFS benchmark fixtures without buffered output reads or writes."""

import argparse
import ctypes
from ctypes import wintypes
import hashlib
import os
from pathlib import Path
import re


FILE_BYTES = 512 << 10
BLOCK_BYTES = 64 << 10
GENERIC_WRITE = 0x40000000
CREATE_NEW = 1
FILE_FLAG_NO_BUFFERING = 0x20000000
FILE_FLAG_WRITE_THROUGH = 0x80000000
FILE_ATTRIBUTE_NORMAL = 0x80
UNSUPPORTED_ATTRIBUTES = 0x400 | 0x200 | 0x800 | 0x1000 | 0x4000
INVALID_HANDLE = ctypes.c_void_p(-1).value


def read_source(path, expected):
    with path.open("rb") as source:
        info = os.fstat(source.fileno())
        if info.st_size != FILE_BYTES or info.st_file_attributes & UNSUPPORTED_ATTRIBUTES:
            raise ValueError("source must be a normal 512 KiB file")
        data = source.read(FILE_BYTES + 1)
    if len(data) != FILE_BYTES or hashlib.sha256(data).hexdigest() != expected:
        raise ValueError("source bytes do not match the expected 512 KiB SHA-256")
    return data


class DirectWriter:
    def __init__(self, write_extent=BLOCK_BYTES):
        if not 0 < write_extent <= 0xFFFFFFFF or write_extent % BLOCK_BYTES:
            raise ValueError("write extent must be a positive 64 KiB multiple")
        self.write_extent = write_extent
        kernel = ctypes.WinDLL("kernel32", use_last_error=True)

        def bind(name, result, *arguments):
            function = getattr(kernel, name)
            function.restype = result
            function.argtypes = arguments
            return function

        handle, dword, pointer = wintypes.HANDLE, wintypes.DWORD, ctypes.c_void_p
        self.open_file = bind("CreateFileW", handle, wintypes.LPCWSTR, dword, dword,
                              pointer, dword, dword, handle)
        self.write = bind("WriteFile", wintypes.BOOL, handle, pointer, dword,
                          ctypes.POINTER(dword), pointer)
        self.flush = bind("FlushFileBuffers", wintypes.BOOL, handle)
        self.close = bind("CloseHandle", wintypes.BOOL, handle)
        self.allocation = ctypes.create_string_buffer(write_extent + BLOCK_BYTES - 1)
        self.aligned = (ctypes.addressof(self.allocation) + BLOCK_BYTES - 1) & ~(BLOCK_BYTES - 1)

    def fixture(self, path, data, *, verify_path=True):
        extent = self.write_extent
        if not data or len(data) % extent:
            raise ValueError("fixture length must be a positive multiple of the write extent")
        flags = FILE_ATTRIBUTE_NORMAL | FILE_FLAG_NO_BUFFERING | FILE_FLAG_WRITE_THROUGH
        handle = self.open_file(str(path), GENERIC_WRITE, 0, None, CREATE_NEW, flags, None)
        if handle == INVALID_HANDLE:
            raise ctypes.WinError(ctypes.get_last_error())
        try:
            for offset in range(0, len(data), extent):
                ctypes.memmove(self.aligned, data[offset:offset + extent], extent)
                written = wintypes.DWORD()
                if not self.write(handle, self.aligned, extent, ctypes.byref(written), None):
                    raise ctypes.WinError(ctypes.get_last_error())
                if written.value != extent:
                    raise OSError(f"short direct write at offset {offset}: {written.value} bytes")
            if not self.flush(handle):
                raise ctypes.WinError(ctypes.get_last_error())
        except BaseException:
            self.close(handle)
            raise
        if not self.close(handle):
            raise ctypes.WinError(ctypes.get_last_error())
        if verify_path:
            # The separate preparation tool may inspect the path but must not read its data.
            info = path.stat()
            if info.st_size != len(data) or info.st_file_attributes & UNSUPPORTED_ATTRIBUTES:
                raise ValueError("output is not a normal file of the expected length")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path, help="known-good 512 KiB input")
    parser.add_argument("output", type=Path, help="new fixture directory in an existing directory")
    parser.add_argument("--sha256", required=True, help="known SHA-256 of the input")
    parser.add_argument("--include-partial", action="store_true", help="prepare the two 512-byte read fixtures")
    args = parser.parse_args()
    digest = args.sha256.lower()
    if os.name != "nt":
        parser.error("fixture preparation requires Windows")
    if re.fullmatch(r"[0-9a-f]{64}", digest) is None:
        parser.error("--sha256 must contain 64 hexadecimal characters")
    try:
        source = args.source.resolve(strict=True)
        if not source.is_file():
            raise ValueError("source must be a regular file")
        data = read_source(source, digest)
        output = args.output.resolve()
        output.mkdir()
        writer = DirectWriter()
        cases = ("4k", "16k", "64k", "partial") if args.include_partial else ("4k", "16k", "64k")
        for image in ("baseline", "candidate"):
            for case in cases:
                path = output / f"{image}-{case}.bin"
                try:
                    writer.fixture(path, data)
                except (OSError, ValueError) as error:
                    raise OSError(f"{path}: {error}") from error
        with (output / "fixture.sha256").open("x", encoding="ascii") as manifest:
            manifest.write(digest + "\n")
    except (OSError, ValueError) as error:
        parser.exit(1, f"{error}\n")
    print(output)


if __name__ == "__main__":
    main()
