#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
mklittlefs_py_easy.py —— 给小白的极简版

用法（只认一个路径参数）：
    python mklittlefs_py_easy.py <路径>

参数：
    路径可以是：
        - 目录：把整个目录打包成 bk.bin
        - 单个文件：把该文件直接打包成 bk.bin（不带目录前缀）
        - .bin 镜像文件：自动解包到 bk_解包/ 目录

固定参数（与 TuyaOpen 资源分区一致）：
    -b 4096        块大小
    -p 256         page 大小
    -s 1048576     镜像大小 1MB
    -o bk_解包/    解包输出目录

依赖：pip install littlefs-python==0.4.0

⚠️ 注意：会自动取当前目录下的 bk.bin / bk_解包/ 命名，
   如有重名会自动加 _1 _2 后缀避免覆盖。
"""

import os
import sys
from pathlib import Path

# ===== 强制依赖 0.4.0 =====
try:
    from littlefs import LittleFS
    from littlefs.context import UserContext
except ImportError:
    sys.stderr.write(
        "[ERROR] 缺少依赖 littlefs-python，请先执行：\n"
        "        pip install littlefs-python==0.4.0\n"
    )
    sys.exit(1)

try:
    from littlefs.lfs import __LFS_VERSION__, __LFS_DISK_VERSION__
    if __LFS_DISK_VERSION__[0] != 2 or __LFS_DISK_VERSION__[1] != 0:
        sys.stderr.write(
            f"[WARN] 当前 littlefs-python disk version = {__LFS_DISK_VERSION__}，"
            f"不是 (2, 0)\n"
            f"       设备可能无法读取！请执行：\n"
            f"       pip install littlefs-python==0.4.0 --force-reinstall\n"
        )
except ImportError:
    pass


# ===== 固定参数 =====
BLOCK = 4096
PAGE  = 256
SIZE  = 1024 * 1024   # 1MB
OUT_DIR = "bk_解包"   # 仅作 fallback，实际解包目录名跟随 bin 文件名
OUT_BIN  = "bk.bin"


# ===== 文件后端（必须自己实现，0.4.0 没 UserContextFile） =====
class FileContext(UserContext):
    def __init__(self, path: str, size: int, writable: bool = True):
        super().__init__(size)
        self.path = path
        self.writable = writable
        if writable:
            with open(path, "wb") as f:
                f.write(bytes([0xFF]) * size)
        else:
            with open(path, "rb") as f:
                data = f.read()
            data = data + bytes([0xFF]) * (size - len(data)) if len(data) < size else data[:size]
            self.buffer = bytearray(data)

    def prog(self, cfg, block: int, off: int, data) -> int:
        r = super().prog(cfg, block, off, data)
        if self.writable: self._flush()
        return r

    def erase(self, cfg, block: int) -> int:
        r = super().erase(cfg, block)
        if self.writable: self._flush()
        return r

    def _flush(self):
        with open(self.path, "r+b") as f:
            f.write(self.buffer)


# ===== 防止重名覆盖 =====
def _unique_name(p: str) -> str:
    p = Path(p)
    if not p.exists():
        return p
    i = 1
    while True:
        cand = p.with_name(f"{p.stem}_{i}{p.suffix}")
        if not cand.exists():
            return cand
        i += 1


# ===== 三种模式 =====
def _type_is_dir(st) -> bool:
    return getattr(st, "type", None) == 2


def do_pack_dir(pack_dir: str, out_bin: str):
    """打包目录"""
    pack_dir = Path(pack_dir)
    raw_total = sum((Path(r) / f).stat().st_size for r, _, fs in os.walk(pack_dir) for f in fs)
    overhead = max(BLOCK * 4, int(SIZE * 0.2))
    if raw_total > SIZE - overhead:
        sys.stderr.write(
            f"[ERROR] 源文件 {raw_total/1024:.1f} KB 超过镜像可用空间\n"
            f"        镜像 1MB，预留元数据约 {overhead/1024:.0f} KB\n"
            f"        → 减少源文件或拆成多个 1MB 镜像\n"
        )
        sys.exit(2)

    ctx = FileContext(out_bin, SIZE)
    fs = LittleFS(mount=False, block_size=BLOCK, block_count=SIZE // BLOCK,
                  read_size=PAGE, prog_size=PAGE, cache_size=BLOCK,
                  lookahead_size=128, context=ctx)
    fs.format(); fs.mount()

    # 建目录
    dirs = set()
    for r, ds, _ in os.walk(pack_dir):
        for d in ds:
            rel = "/" + str((Path(r) / d).relative_to(pack_dir)).replace(os.sep, "/")
            dirs.add(rel)
    for d in sorted(dirs, key=lambda x: x.count("/")):
        try: fs.mkdir(d)
        except: pass

    # 写文件
    n = 0
    for r, _, fs_names in os.walk(pack_dir):
        for name in fs_names:
            local = Path(r) / name
            arc = "/" + str(local.relative_to(pack_dir)).replace(os.sep, "/")
            with open(local, "rb") as s, fs.open(arc, "wb") as d:
                d.write(s.read())
            n += 1
    try: fs.sync()
    except: pass
    try: ctx._flush()
    except: pass

    print(f"[OK] 打包完成：{out_bin}")
    print(f"     共 {n} 个文件，原始 {raw_total/1024:.1f} KB")


def do_pack_single(local_file: str, out_bin: str):
    """打包单个文件（不带目录前缀）"""
    sz = os.path.getsize(local_file)
    overhead = max(BLOCK * 4, int(SIZE * 0.2))
    if sz > SIZE - overhead:
        sys.stderr.write(f"[ERROR] 文件 {sz/1024:.1f} KB 超过镜像可用空间\n")
        sys.exit(2)

    ctx = FileContext(out_bin, SIZE)
    fs = LittleFS(mount=False, block_size=BLOCK, block_count=SIZE // BLOCK,
                  read_size=PAGE, prog_size=PAGE, cache_size=BLOCK,
                  lookahead_size=128, context=ctx)
    fs.format(); fs.mount()
    name = Path(local_file).name
    with open(local_file, "rb") as s, fs.open("/" + name, "wb") as d:
        d.write(s.read())
    try: fs.sync()
    except: pass
    try: ctx._flush()
    except: pass

    print(f"[OK] 打包完成：{out_bin}")
    print(f"     1 个文件 {name} ({sz/1024:.1f} KB)")


def do_unpack(bin_path: str, out_dir: str):
    """解包"""
    out_dir = _unique_name(out_dir)
    out_dir.mkdir(parents=True, exist_ok=True)

    file_size = os.path.getsize(bin_path)
    ctx = FileContext(bin_path, file_size, writable=False)
    fs = LittleFS(block_size=BLOCK, block_count=file_size // BLOCK,
                  read_size=PAGE, prog_size=PAGE, cache_size=BLOCK,
                  lookahead_size=128, context=ctx)
    try:
        fs.mount()
    except Exception as e:
        sys.stderr.write(f"[ERROR] 挂载失败：{e}\n")
        sys.exit(3)

    def walk(path):
        for st in fs.scandir(path):
            full = path.rstrip("/") + "/" + st.name
            local = out_dir / full.lstrip("/")
            local.parent.mkdir(parents=True, exist_ok=True)
            if _type_is_dir(st):
                local.mkdir(parents=True, exist_ok=True)
                walk(full)
            else:
                with fs.open(full, "rb") as f:
                    local.write_bytes(f.read())
    walk("/")
    print(f"[OK] 解包完成：{out_dir}/")


# ===== 主入口 =====
def main():
    print("=" * 60)
    print("  mklittlefs 极简版 —— 把路径丢进来就行")
    print("=" * 60)

    if len(sys.argv) != 2 or sys.argv[1] in ("-h", "--help", "/?"):
        print(__doc__)
        sys.exit(0 if len(sys.argv) >= 2 else 1)

    target = sys.argv[1]
    if not os.path.exists(target):
        sys.stderr.write(f"[ERROR] 路径不存在：{target}\n")
        sys.exit(1)

    if os.path.isfile(target):
        if target.lower().endswith(".bin"):
            # .bin → 解包，输出目录名跟 bin 文件名走
            print(f"[模式] 解包镜像：{target}")
            out_name = Path(target).stem + "_解包"
            out = _unique_name(out_name)
            do_unpack(target, out)
        else:
            # 单文件 → 打包
            print(f"[模式] 打包单文件：{target}")
            out = _unique_name(OUT_BIN)
            do_pack_single(target, out)
    else:
        # 目录 → 打包
        print(f"[模式] 打包目录：{target}")
        out = _unique_name(OUT_BIN)
        do_pack_dir(target, out)


if __name__ == "__main__":
    main()
