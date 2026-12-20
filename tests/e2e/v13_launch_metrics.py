"""Windows x64 metrics for the app owned by the launch harness and its VM.

Resident pages are a training signal, not a file I/O trace. Disk samples
include all activity in the guest, including unrelated background reads.
"""
import ctypes as ct
from ctypes import wintypes as wt
from pathlib import Path

if ct.sizeof(ct.c_void_p) != 8:
    raise RuntimeError("Launch metrics require 64-bit Python")

PAGE = 4096  # Windows x64 base page size


class _ModuleInfo(ct.Structure):
    _fields_ = [("base", wt.LPVOID), ("size", wt.DWORD), ("entry", wt.LPVOID)]


class _Page(ct.Structure):
    _fields_ = [("address", wt.LPVOID), ("flags", ct.c_size_t)]


class _RawCounter(ct.Structure):
    _fields_ = [("status", wt.DWORD), ("time", wt.FILETIME),
                ("first", ct.c_longlong), ("second", ct.c_longlong),
                ("count", wt.DWORD)]


def _bind(dll, name, result, *args):
    fn = getattr(dll, name)
    fn.argtypes = args
    fn.restype = result
    return fn


_kernel = ct.WinDLL("kernel32", use_last_error=True)
_query_job = _bind(_kernel, "QueryInformationJobObject", wt.BOOL, wt.HANDLE,
                   wt.INT, wt.LPVOID, wt.DWORD, ct.POINTER(wt.DWORD))
_enum = _bind(_kernel, "K32EnumProcessModules", wt.BOOL, wt.HANDLE,
              ct.POINTER(wt.HMODULE), wt.DWORD, ct.POINTER(wt.DWORD))
_info = _bind(_kernel, "K32GetModuleInformation", wt.BOOL, wt.HANDLE,
              wt.HMODULE, ct.POINTER(_ModuleInfo), wt.DWORD)
_working_set = _bind(_kernel, "K32QueryWorkingSetEx", wt.BOOL, wt.HANDLE,
                     ct.POINTER(_Page), wt.DWORD)


class _JobAccounting(ct.Structure):
    # JOBOBJECT_BASIC_AND_IO_ACCOUNTING_INFORMATION in the x64 SDK.
    _fields_ = [("user", ct.c_longlong), ("kernel", ct.c_longlong),
                ("period_user", ct.c_longlong), ("period_kernel", ct.c_longlong),
                ("faults", wt.DWORD), ("processes", wt.DWORD),
                ("active", wt.DWORD), ("terminated", wt.DWORD),
                ("reads", ct.c_ulonglong), ("writes", ct.c_ulonglong),
                ("other", ct.c_ulonglong), ("read_bytes", ct.c_ulonglong),
                ("write_bytes", ct.c_ulonglong), ("other_bytes", ct.c_ulonglong)]


def job_metrics(job):
    """Job totals include exited child processes. Transfers are logical I/O."""
    info, size = _JobAccounting(), wt.DWORD()
    if not _query_job(job, 8, ct.byref(info), ct.sizeof(info), ct.byref(size)):
        raise ct.WinError(ct.get_last_error())
    if size.value != ct.sizeof(info) or not info.processes:
        raise RuntimeError("Incomplete application job accounting")
    return dict(job_cpu_ms=(info.user + info.kernel) / 10000,
                job_processes=info.processes, job_faults=info.faults,
                job_read_transfer=info.read_bytes, job_read_ops=info.reads)


def capture_image_pages(proc: int, path: Path) -> int:
    """Save the main image size and ascending resident page numbers.

    proc is the harness's existing child handle. No page contents or absolute
    addresses are written. The caller retains ownership of the handle.
    """
    main, needed = wt.HMODULE(), wt.DWORD()
    # Only the first module (the main image) is needed. The loader may also
    # report the size of a longer list containing DLLs.
    if not _enum(proc, ct.byref(main), ct.sizeof(main), ct.byref(needed)):
        raise ct.WinError(ct.get_last_error())
    if not main.value or needed.value < ct.sizeof(main):
        raise RuntimeError("Main image unavailable")
    info = _ModuleInfo()
    if not _info(proc, main, ct.byref(info), ct.sizeof(info)):
        raise ct.WinError(ct.get_last_error())
    if not info.size or info.base != main.value or info.base % PAGE:
        raise RuntimeError("Invalid main image geometry")

    pages = (_Page * ((info.size + PAGE - 1) // PAGE))()
    for i, page in enumerate(pages):
        page.address = info.base + i * PAGE
    if not _working_set(proc, pages, ct.sizeof(pages)):
        raise ct.WinError(ct.get_last_error())
    # PSAPI_WORKING_SET_EX_BLOCK.Valid is the low bit of Flags.
    indices = [str(i) for i, page in enumerate(pages) if page.flags & 1]
    if not indices:
        raise RuntimeError("No resident image pages observed")
    with path.open("x", encoding="ascii", newline="\n") as output:
        output.write(f"{info.size}\n{' '.join(indices)}\n")
    return len(indices)


_pdh = ct.WinDLL("pdh")
_open = _bind(_pdh, "PdhOpenQueryW", wt.DWORD, wt.LPCWSTR, ct.c_size_t, ct.POINTER(wt.HANDLE))
_add = _bind(_pdh, "PdhAddEnglishCounterW", wt.DWORD, wt.HANDLE,
             wt.LPCWSTR, ct.c_size_t, ct.POINTER(wt.HANDLE))
_collect = _bind(_pdh, "PdhCollectQueryData", wt.DWORD, wt.HANDLE)
_raw = _bind(_pdh, "PdhGetRawCounterValue", wt.DWORD, wt.HANDLE,
             ct.POINTER(wt.DWORD), ct.POINTER(_RawCounter))
_close = _bind(_pdh, "PdhCloseQuery", wt.DWORD, wt.HANDLE)


def _check(status, operation):
    if status:
        raise OSError(f"{operation} returned PDH status 0x{status:08X}")


class GuestDisk:
    """Sample cumulative (bytes read, read operations) across guest disks."""

    def __init__(self):
        self.query = wt.HANDLE()
        self.bytes = wt.HANDLE()
        self.ops = wt.HANDLE()
        self.previous = None

    def __enter__(self):
        if self.query.value:
            raise RuntimeError("PDH query already open")
        _check(_open(None, 0, ct.byref(self.query)), "PdhOpenQuery")
        try:
            for name, counter in (("Disk Read Bytes/sec", self.bytes), ("Disk Reads/sec", self.ops)):
                path = rf"\PhysicalDisk(_Total)\{name}"
                _check(_add(self.query, path, 0, ct.byref(counter)), path)
            self.previous = None
            self.sample()  # Initialize the provider before any timed launch.
        except BaseException:
            self.__exit__(None, None, None)
            raise
        return self

    def __exit__(self, exc_type, exc, tb):
        status = _close(self.query)
        self.query.value = None
        if exc_type is None:
            _check(status, "PdhCloseQuery")

    @staticmethod
    def _total(counter):
        value = _RawCounter()
        _check(_raw(counter, None, ct.byref(value)), "PdhGetRawCounterValue")
        if value.status not in (0, 1):  # PDH_CSTATUS_VALID_DATA / NEW_DATA
            _check(value.status, "PhysicalDisk counter")
        # For these rate counters only the unformatted numerator is cumulative.
        return value.first

    def sample(self) -> tuple[int, int]:
        if not self.query.value:
            raise RuntimeError("PDH query not open")
        _check(_collect(self.query), "PdhCollectQueryData")
        current = self._total(self.bytes), self._total(self.ops)
        if self.previous and any(a < b for a, b in zip(current, self.previous)):
            raise RuntimeError("Guest disk counter reset during measurement")
        self.previous = current
        return current
