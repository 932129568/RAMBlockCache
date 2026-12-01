#!/usr/bin/env python3
"""RAMBlockCache V11.0 Encoding & Line-Ending Contract Verifier."""
import sys
from pathlib import Path

UTF8_BOM = b"\xef\xbb\xbf"

def check_tree(root: Path) -> int:
    errors = []
    skip_parts = {"archive", ".git", "node_modules", "target", "x64", "bin", "obj"}
    for p in sorted(root.rglob("*")):
        if not p.is_file():
            continue
        if any(part in skip_parts for part in p.relative_to(root).parts):
            continue
        raw = p.read_bytes()
        ext = p.suffix.lower()
        has_bom = raw.startswith(UTF8_BOM)
        has_crlf = b"\r\n" in raw
        has_bare_lf = b"\n" in raw.replace(b"\r\n", b"")

        if ext == ".ps1":
            if not has_bom:
                errors.append(f"{p}: .ps1 must have UTF-8 BOM")
            if has_bare_lf:
                errors.append(f"{p}: .ps1 must use CRLF")
        elif ext == ".cmd":
            if has_bom:
                errors.append(f"{p}: .cmd must not have BOM")
            try:
                raw.decode("ascii")
            except UnicodeDecodeError:
                errors.append(f"{p}: .cmd must be pure ASCII")
            if has_bare_lf:
                errors.append(f"{p}: .cmd must use CRLF")
        elif ext == ".py":
            if has_bom:
                errors.append(f"{p}: .py must not have BOM")
            if has_crlf:
                errors.append(f"{p}: .py must use LF")

    if errors:
        for e in errors:
            print(f"[FAIL] {e}")
        return 1
    print("[PASS] All V11.0 package files conform to repository encoding contracts.")
    return 0

if __name__ == "__main__":
    target = Path(sys.argv[1]) if len(sys.argv) > 1 else Path(".")
    sys.exit(check_tree(target))
