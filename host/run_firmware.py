"""编译固件测试程序，并在仿真器里跑同一份 C。"""

from __future__ import annotations

import struct
import subprocess
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SIM = ROOT / "firmware" / "sim"
APP_INC = ROOT / "firmware" / "App" / "Inc"
APP_SRC = ROOT / "firmware" / "App" / "Src"
BUILD = SIM / "build"

GCC_CANDIDATES = [
    Path(r"C:\Program Files (x86)\Arm GNU Toolchain arm-none-eabi\13.2 Rel1\bin\arm-none-eabi-gcc.exe"),
    Path(r"C:\Program Files (x86)\GNU Arm Embedded Toolchain\10 2021.10\bin\arm-none-eabi-gcc.exe"),
]

SAMPLES = ["front", "back", "blank", "round", "dust"]
OUT_FIELDS = (
    "magic", "code", "cx", "cy", "side", "found", "hx", "hy", "ax", "ay",
    "tx", "ty", "tex10", "flip", "conf", "x_mm10", "area", "elong10", "ann_ok", "z_mm10",
)


def _tool(name: str) -> Path:
    for gcc in GCC_CANDIDATES:
        if gcc.is_file():
            return gcc.with_name(name)
    raise FileNotFoundError("找不到 arm-none-eabi-gcc")


def _nm(elf: Path) -> dict[str, int]:
    out = subprocess.check_output([str(_tool("arm-none-eabi-nm.exe")), str(elf)], text=True, errors="replace")
    syms = {}
    for line in out.splitlines():
        parts = line.split()
        if len(parts) >= 3 and parts[0] not in {"U"}:
            try:
                syms[parts[-1]] = int(parts[0], 16)
            except ValueError:
                continue
    return syms


def build() -> tuple[Path, Path]:
    BUILD.mkdir(parents=True, exist_ok=True)
    gcc = _tool("arm-none-eabi-gcc.exe")
    objcopy = _tool("arm-none-eabi-objcopy.exe")
    objects = []
    for name in SAMPLES:
        raw = SIM / "samples" / f"{name}.raw"
        obj = BUILD / f"{name}.o"
        subprocess.check_call(
            [str(objcopy), "-I", "binary", "-O", "elf32-littlearm", "-B", "arm", str(raw.name), str(obj.name)],
            cwd=raw.parent,
        )
        # objcopy 把输出写到 cwd 时，目标名如果是绝对路径会忽略 cwd。上面用了文件名。
        produced = raw.parent / obj.name
        if produced != obj:
            produced.replace(obj)
        objects.append(obj)
    sources = [
        SIM / "startup.c",
        SIM / "syscalls.c",
        SIM / "bare_main.c",
        *sorted(APP_SRC.glob("*.c")),
    ]
    elf = BUILD / "brow_test.elf"
    binary = BUILD / "brow_test.bin"
    cmd = [
        str(gcc),
        "-std=c11", "-Wall", "-Wextra", "-Werror", "-Os",
        "-mcpu=cortex-m4", "-mthumb", "-mfloat-abi=soft",
        "-ffunction-sections", "-fdata-sections", "-fno-common",
        f"-I{APP_INC}",
        "-T", str(SIM / "link.ld"),
        "-nostartfiles",
        "-Wl,--gc-sections",
        "-Wl,--no-warn-rwx-segments",
        f"-Wl,-Map={BUILD / 'brow_test.map'}",
        "-o", str(elf),
        *[str(p) for p in sources],
        *[str(p) for p in objects],
        "-lc", "-lm", "-lgcc",
    ]
    subprocess.check_call(cmd, cwd=SIM)
    subprocess.check_call([str(objcopy), "-O", "binary", str(elf), str(binary)])
    return elf, binary


def execute(elf: Path, binary: Path) -> dict:
    from unicorn import Uc, UC_ARCH_ARM, UC_MODE_MCLASS, UC_MODE_THUMB, UC_HOOK_CODE, UC_HOOK_MEM_UNMAPPED
    from unicorn.arm_const import UC_ARM_REG_PC, UC_ARM_REG_SP

    code = binary.read_bytes()
    if code[:4] != bytes.fromhex("00001e20"):
        raise RuntimeError(f"测试程序入口不对，前 4 字节是 {code[:4].hex()}")
    syms = _nm(elf)
    for name in ("g_out", "brow_test_done", "Reset_Handler"):
        if name not in syms:
            sample = ", ".join(list(syms)[:6])
            raise RuntimeError(f"缺少符号 {name}，elf={elf}，符号数={len(syms)}，例如 {sample}")
    base = 0x20000000
    size = 2 * 1024 * 1024
    if len(code) > size:
        raise RuntimeError("测试程序超出 2MB")
    mu = Uc(UC_ARCH_ARM, UC_MODE_THUMB | UC_MODE_MCLASS)
    mu.mem_map(base, size)
    mu.mem_write(base, code)
    sp = int.from_bytes(code[0:4], "little")
    reset = int.from_bytes(code[4:8], "little")
    mu.reg_write(UC_ARM_REG_SP, sp)
    done = syms["brow_test_done"] & ~1
    faults: list[int] = []

    def on_code(uc, address, _size, _user):
        if address == done:
            uc.emu_stop()

    def on_fault(_uc, _access, address, _size, _value, _user):
        faults.append(address)
        return False

    mu.hook_add(UC_HOOK_CODE, on_code)
    mu.hook_add(UC_HOOK_MEM_UNMAPPED, on_fault)
    mu.emu_start(reset | 1, 0, timeout=180 * 1000 * 1000, count=1_500_000_000)
    raw = bytes(mu.mem_read(syms["g_out"], 80))
    values = struct.unpack("<I19i", raw)
    result = dict(zip(OUT_FIELDS, values))
    result["pc"] = mu.reg_read(UC_ARM_REG_PC)
    result["faults"] = faults
    if result["magic"] != 0xB2006F6B:
        raise RuntimeError(f"固件测试没有跑完 magic={result['magic']:08x} pc={result['pc']:08x} faults={faults[:4]}")
    return result
