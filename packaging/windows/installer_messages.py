"""Localize the NSIS bootstrap error before the compiler builds the installer."""
from pathlib import Path
import sys

# NSIS checks the temporary directory before loading the script or its language table.
ORIGINAL = "Error writing temporary file. Make sure your temp folder is valid."
GUIDANCE = ("临时文件写入失败。\r\n"
            "请把安装包复制到“下载”文件夹后双击，无需管理员权限。\r\n"
            "若仍失败，请检查 %TEMP% 权限和磁盘空间。")


def localize_header(path: Path) -> None:
    # !tempfile gives the compiler a private scratch file. Never edit a finished EXE.
    if path.suffix.lower() != ".tmp" or path.is_symlink() or path.stat().st_size > 2 * 1024 * 1024:
        raise ValueError("Expected a temporary NSIS header")
    data = path.read_bytes()
    old = (ORIGINAL + "\0").encode("utf-16-le")
    new = (GUIDANCE + "\0").encode("utf-16-le")
    if not data.startswith(b"MZ") or data.count(old) != 1 or len(new) > len(old):
        raise ValueError("Unexpected NSIS Unicode header or message length")
    path.write_bytes(data.replace(old, new.ljust(len(old), b"\0"), 1))


if __name__ == "__main__":
    localize_header(Path(sys.argv[1]))
