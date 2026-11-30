"""SDCC wrapper that works around an sdasstm8 crash in STM8 debug builds.

SDCC (3.9.1 and 4.1) emits a broken .debug_frame FDE for naked functions
(e.g. sduino's IMPLEMENT_ISR interrupt handlers):

    .dw 0,(null)-(null)

sdasstm8 segfaults on that line, so any `--debug --out-fmt-elf` build fails
silently with "Error 1". This wrapper compiles to .asm (-S), rewrites the bad
address range to 0 (zero-length FDE, harmless), then assembles it the same way
SDCC would (`sdasstm8 -plosgffwy`).

Usage (set by utils/pio_sdcc_debug_fix.py):
    python sdcc_debug_cc.py <sdcc> -o <out.rel> -c <args...> <src.c>
"""
import os
import re
import subprocess
import sys

BAD_FDE = re.compile(r"\(null\)-\(null\)")


def main(argv):
    cc, args = argv[0], argv[1:]
    if "--debug" not in args or "-c" not in args or "-o" not in args:
        return subprocess.call([cc] + args)

    out_idx = args.index("-o") + 1
    rel_path = args[out_idx]
    asm_path = os.path.splitext(rel_path)[0] + ".asm"

    cc_args = list(args)
    cc_args[cc_args.index("-c")] = "-S"
    cc_args[out_idx] = asm_path
    # Forward slashes in the source path: SDCC writes it into DWARF unescaped, so
    # "src\projects\brin-..." turns "\b" into a backspace and GDB cannot find the file
    cc_args = [a.replace("\\", "/") if a.lower().endswith(".c") else a for a in cc_args]
    rc = subprocess.call([cc] + cc_args)
    if rc != 0:
        return rc

    # newline="": keep SDCC's LF endings, CRLF breaks sdar's library index
    with open(asm_path, "r", encoding="latin-1", newline="") as f:
        text = f.read()
    fixed = BAD_FDE.sub("0", text)
    if fixed != text:
        with open(asm_path, "w", encoding="latin-1", newline="") as f:
            f.write(fixed)

    asm = os.path.join(os.path.dirname(cc), "sdasstm8") if os.path.dirname(cc) else "sdasstm8"
    rc = subprocess.call([asm, "-plosgffwy", asm_path])  # writes <name>.rel next to .asm
    if rc != 0:
        return rc

    # sdas prepends ";!FILE <asm path>" in ELF debug mode; sdar/sdnm 3.9.1 cannot
    # parse it, so archived modules drop out of the library index (undefined symbols).
    with open(rel_path, "rb") as f:
        rel = f.read()
    if rel.startswith(b";!FILE"):
        with open(rel_path, "wb") as f:
            f.write(rel[rel.index(b"\n") + 1:])
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
