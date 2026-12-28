#!/usr/bin/env python3
"""Render the same local applications in two Aster hosts. Never use fallback."""
from pathlib import Path
import argparse
import csv
import re
import shutil
import struct
import subprocess


def click(x, y):
    events = bytearray()
    for kind, buttons in [(0, 1), (2, 0)]:
        event = bytearray(156)
        event[:4] = b'AIN1'
        struct.pack_into('<IIIQQIIi', event, 4, 156, kind, 0, 0, 91, 0, buttons, 0)
        struct.pack_into('<fffff', event, 44, x, y, 0, 0, .5 if buttons else 0)
        events.extend(event)
    return events


def render(out, binary, mode, name, app, size, budget, pos):
    base = out / (name + '-' + mode)
    target = base.with_suffix('.argb')
    args = [binary, '--app', app, '--backend', mode, '--headless', '--frames', '1',
            '--viewport', '%dx%d' % size, '--budget-mib', str(budget), '--dump', target]
    if pos:
        replay = out / (name + '.ainp')
        replay.write_bytes(click(*pos))
        args.extend(['--replay', replay])
    run = subprocess.run(args, cwd=out, capture_output=True, text=True, timeout=40)
    log = run.stdout + run.stderr
    base.with_suffix('.log').write_text(log)
    backend = 3 if mode == 'roman' else 0
    if run.returncode or f'status=ok exceptions=0 backend={backend} ' not in log:
        raise RuntimeError(f'{name} {mode}: {log[-700:]}')
    data = target.read_bytes()
    if len(data) != size[0]*size[1]*4:
        raise ValueError(f'Unexpected dump length for {target}')
    return data, int(re.search(r'heap_peak=(\d+)', log)[1])


def main():
    p = argparse.ArgumentParser(description=__doc__)
    for opt in ['roman', 'cairo', 'aster', 'player', 'font', 'out']:
        p.add_argument('--' + opt, type=lambda x: Path(x).resolve(), required=True)
    a = p.parse_args()
    a.out.mkdir(parents=True, exist_ok=True)
    cases = [(name, a.player, (240, 280), 8, xy) for name, xy in
             [('player', None), ('play', (120, 208)), ('next', (196, 211)),
              ('library', (120, 257)), ('saved', (201, 259))]]
    cases.append(('workbench', a.aster/'examples/emb-workbench', (240, 280), 8, None))
    html = Path(__file__).with_name('cards.html').read_text()
    for count, budget in [(28, 8), (256, 16)]:
        folder = a.out / f'cards-{count}'
        folder.mkdir(exist_ok=True)
        (folder/'index.html').write_text(html.replace('i<256', f'i<{count}'))
        shutil.copyfile(a.font, folder/'NotoSans-Regular.ttf')
        cases.append((folder.name, folder, (800, 480), budget, None))
    with (a.out/'comparison.csv').open('w', newline='') as f:
        w = csv.writer(f)
        w.writerow(['scene', 'budget_mib', 'pixels', 'different', 'max_channel_delta',
                    'mean_abs_channel_delta', 'roman_peak_bytes', 'cairo_peak_bytes'])
        for case in cases:
            name, app, size, budget, pos = case
            left, lp = render(a.out, a.roman, 'roman', *case)
            right, rp = render(a.out, a.cairo, 'cairo', *case)
            if name == 'player':
                initial = (left, right)
            elif pos and (left == initial[0] or right == initial[1]):
                raise RuntimeError(f'{name}: replay did not change both frames')
            n = sum(p != q for p, q in zip(memoryview(left).cast('I'), memoryview(right).cast('I')))
            delta = bytes(abs(x-y) for x, y in zip(left, right))
            row = [name, budget, len(left)//4, n, max(delta), round(sum(delta)/len(delta), 6), lp, rp]
            w.writerow(row)
            print(*row)


if __name__ == '__main__':
    main()
