#!/usr/bin/env python3
"""Check an unstripped, single-backend Aster build and optional Spica executable."""
import argparse
from pathlib import Path
import re
import subprocess
import sys


def output(*cmd):
    return subprocess.check_output(cmd, text=True, errors='replace')


def audit(path, archive=False):
    symbols = output('nm', path)
    for fn in ('roman_compose', 'roman_pattern_row', 'roman_filter', 'roman_ink_row'):
        if not re.search(r'\b[Tt] _?' + fn + r'$', symbols, re.M):
            raise SystemExit(f'{path} lacks {fn}, check the backend and use unstripped binaries')
    if re.search(r'pixman|\b_?cairo_', symbols, re.I):
        raise SystemExit(f'Unexpected Pixman or Cairo symbol in {path}')
    if not archive:
        deps = output('otool', '-L', path) if sys.platform == 'darwin' else output('readelf', '-d', path)
        if re.search(r'lib(?:pixman|cairo)', deps, re.I):
            raise SystemExit(f'Unexpected graphics dependency in {path}')
    print(f'PASS {path.name} ({path.stat().st_size:,} bytes)')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('aster_build', type=Path)
    parser.add_argument('--spica-build', type=Path)
    args = parser.parse_args()
    cache = (args.aster_build/'CMakeCache.txt').read_text()
    for name, state in [('ROMAN', 'ON'), ('CAIRO', 'OFF'), ('THORVG', 'OFF')]:
        if not re.search(rf'^ASTER_BACKEND_{name}:BOOL={state}$', cache, re.M):
            raise SystemExit(f'Expected ASTER_BACKEND_{name}={state}')
    rt = args.aster_build/'runtime'
    audit(rt/'libaster_graphics.a', archive=True)
    audit(rt/'aster_view_demo')
    if args.spica_build:
        audit(args.spica_build/'Spica')
        link = args.spica_build/'CMakeFiles/Spica.dir/link.txt'
        if link.exists() and re.search(r'lib(?:aster_)?(?:pixman|cairo)|-l(?:pixman|cairo)', link.read_text(), re.I):
            raise SystemExit('Unexpected Pixman or Cairo input in Spica link command')


if __name__ == '__main__':
    main()
