"""Meson adds POSIX link flags on an ESP-IDF target with newlib headers."""
import os
import sys
cc = "xtensa-esp32s3-elf-gcc"
os.execvp(cc, [cc, *(s for s in sys.argv[1:] if s != "-pthread")])
