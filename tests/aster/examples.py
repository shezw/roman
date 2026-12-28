#!/usr/bin/env python3
"""Compare local Aster example first frames. Record failures, including JS exceptions."""
import argparse
import csv
from pathlib import Path
import re
import subprocess
import tempfile


def capture(exe, backend, app, dest, viewport, budget):
    width, height = map(int, viewport.split('x'))
    run = subprocess.run([exe, '--app', app, '--backend', backend, '--headless', '--frames', '1',
                          '--budget-mib', str(budget), '--viewport', viewport, '--dump', dest],
                         cwd=dest.parent, text=True, capture_output=True, timeout=30)
    m = re.search(r'status=(.*?) exceptions=(\d+)', run.stdout + run.stderr)
    status = list(m.groups()) if m else ['exit ' + str(run.returncode), '-']
    if not run.returncode and dest.is_file() and dest.stat().st_size == width*height*4:
        return status, dest.read_bytes()
    if status == ['ok', '0']:
        status = ['missing or invalid frame', '0']
    return status, None


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--viewport', default='320x240')
    p.add_argument('--budget-mib', type=int, choices=(8, 16), default=8)
    for opt in ['roman', 'cairo', 'aster', 'out']:
        p.add_argument('--' + opt, type=lambda x: Path(x).resolve(), required=True)
    a = p.parse_args()
    a.out.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory() as temp, (a.out/'examples.csv').open('w', newline='') as f:
        w = csv.writer(f)
        w.writerow(['application', 'cairo_status', 'cairo_exceptions', 'roman_status', 'roman_exceptions',
                    'different_pixels', 'mean_abs_channel_delta', 'max_delta'])
        for page in sorted((a.aster/'examples').glob('*/index.html')):
            tag = page.parent.name
            ref, left = capture(a.cairo, 'cairo', page.parent, Path(temp)/(tag+'-cairo.argb'),
                                a.viewport, a.budget_mib)
            got, right = capture(a.roman, 'roman', page.parent, Path(temp)/(tag+'-roman.argb'),
                                 a.viewport, a.budget_mib)
            data = ['', '', '']
            if left and right:
                delta = bytes(abs(x-y) for x, y in zip(left, right))
                n = sum(x != y for x, y in zip(memoryview(left).cast('I'), memoryview(right).cast('I')))
                data = [n, round(sum(delta)/len(delta), 4), max(delta)]
            w.writerow([tag, *ref, *got, *data])


if __name__ == '__main__':
    main()
