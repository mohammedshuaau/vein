"""Swap a verified macOS bundle without changing mapped pages of a running process."""
import ctypes
import os
from pathlib import Path
import sys

staged = Path(sys.argv[1])
live = Path("Vein.app")
if live.is_symlink():
    raise SystemExit("Refusing to replace a symlinked app")
if live.exists():
    # macOS sys/stdio.h. Keep the signed bundle intact at both paths even during the swap.
    RENAME_SWAP = 2
    libc = ctypes.CDLL(None, use_errno=True)
    if libc.renamex_np(os.fsencode(staged), os.fsencode(live), RENAME_SWAP):
        error = ctypes.get_errno()
        raise OSError(error, os.strerror(error))
    # Retain the previous bundle for recovery. Never remove an unknown file from it.
    previous = Path("build/previous-bundle")
    if previous.exists():
        expected = {"Contents/Info.plist", "Contents/MacOS/Vein", "Contents/Resources/Vein.icns", "Contents/_CodeSignature/CodeResources"}
        files = list(previous.rglob("*"))
        if not previous.is_symlink() and not any(f.is_symlink() for f in files) and {str(f.relative_to(previous)) for f in files if f.is_file()} == expected:
            for name in expected:
                (previous / name).unlink()
            for folder in sorted((f for f in files if f.is_dir()), reverse=True):
                folder.rmdir()
            previous.rmdir()
    if not previous.exists():
        staged.rename(previous)
    else:
        print("Previous bundle retained at", staged)
else:
    staged.rename(live)
if not staged.exists():
    staged.parent.rmdir()
