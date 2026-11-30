# PlatformIO pre-script: route C compiles through utils/sdcc_debug_cc.py so
# STM8 debug builds (--debug --out-fmt-elf) do not crash sdasstm8 on naked
# functions. Release builds pass straight through to sdcc.
#
# Usage in platformio.ini:
#   extra_scripts = pre:utils/pio_sdcc_debug_fix.py
import os
import shutil

Import("env")

# The VS Code PIO debug adapter loads symbols with any "*objdump*" found in
# toolchainBinDir, which PIO sets to the SDCC bin dir (no objdump there):
# "Failed to load symbols ... Could not find objdump". Copy STM8 binutils' one in.
_platform = env.PioPlatform()
_sdcc_bin = os.path.join(_platform.get_package_dir("toolchain-sdcc") or "", "bin")
_binutils = _platform.get_package_dir("tool-stm8binutils")
if _binutils and os.path.isdir(_sdcc_bin):
    for _name in ("stm8-objdump.exe", "stm8-objdump"):
        _src = os.path.join(_binutils, "bin", _name)
        _dst = os.path.join(_sdcc_bin, _name)
        if os.path.isfile(_src) and not os.path.isfile(_dst):
            shutil.copy2(_src, _dst)

wrapper = os.path.join(env.subst("$PROJECT_DIR"), "utils", "sdcc_debug_cc.py")
env.Replace(
    CCCOM='"$PYTHONEXE" "%s" $CC -o $TARGET -c $CFLAGS $CCFLAGS $_CCCOMCOM $SOURCES' % wrapper
)
