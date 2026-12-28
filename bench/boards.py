"""Reduce Aster board captures and check each final frame against the same limits as the Mac."""
import argparse
import csv
import hashlib
import math
from pathlib import Path
from statistics import median
from pixels import tolerance


def reduce_board(root, out, rounds, neon, cpu=False):
    with (Path(__file__).parent/'results/border-summary.csv').open() as f:
        cases = [r['case'] for r in csv.DictReader(f)]
    variants = []
    if cpu:
        variants += ['cpucairo', 'cpuroman']
    variants += ['cairo', 'roman']
    if neon:
        variants += ['fastcairo', 'fastroman']
    samples, rows, hashes = [], [], []
    values = {k: {name: [] for name in cases} for k in variants}
    for i in range(1, rounds + 1):
        for k in variants:
            with (root/f'{k}-{i}.csv').open() as f:
                data = list(csv.reader(f))
            if [r[0] for r in data] != cases:
                raise ValueError(f'{k} round {i}: missing, duplicated or out-of-order case')
            for name, us, peak, calls in data:
                if not (math.isfinite(float(us)) and float(us)>0 and int(peak)>=0
                        and math.isfinite(float(calls)) and float(calls)>=0):
                    raise ValueError(f'{k}/{i}/{name}: invalid sample')
                samples.append([i, k, name, us, peak, calls])
                values[k][name].append((float(us),int(peak)))
    base = 2 if cpu else 0
    for name in cases:
        size = 192*112*(1 if name in ('gaussian_a8','glyph_a8','extract') else 4)
        frames = [(root/f'{k}-frames'/(name+'.bin')).read_bytes() for k in variants]
        if any(len(f)!=size for f in frames):
            raise ValueError(f'{name}: invalid frame length')
        if neon and frames[base+2:base+4] != frames[base:base+2]:
            raise ValueError(f'{name}: acceleration changed output')
        if cpu:
            for idx in (0, 1):
                diff = max(abs(x-y) for x,y in zip(frames[idx], frames[base+idx]))
                if diff > 1:
                    raise ValueError(f'{name}: cpu vs stock channel diff {diff}')
        hashes.append([name, *(hashlib.sha256(f).hexdigest() for f in frames[base:base+2])])
        err = bytes(abs(x-y) for x,y in zip(*frames[base:base+2]))
        mae, worst = sum(err)/size, max(err)
        limit, avg = tolerance(name)
        if worst > limit or mae > avg:
            raise ValueError(f'{name}: max {worst}, MAE {mae:.6f}')
        times = [median(t[0] for t in values[k][name]) for k in variants]
        ratios = [round(x/y, 4) for x,y in zip(times[::2], times[1::2])]
        rows.append([name,*times,*ratios,round(mae,6),worst,
                     *(max(t[1] for t in values[k][name]) for k in variants)])
    out.mkdir(parents=True, exist_ok=True)
    def save(filename, header, data):
        with (out/filename).open('w',newline='') as f:
            w = csv.writer(f,lineterminator='\n')
            w.writerow(header)
            w.writerows(data)
    save('samples.csv',['round','variant','case','us','extra_peak_bytes','allocs'],samples)
    save('frames.csv',['case','cairo_sha256','roman_sha256'],hashes)
    ratio_cols = [*(['cpu_cairo_over_roman'] if cpu else []), 'cairo_over_roman',
                  *(['neon_cairo_over_roman'] if neon else [])]
    save('summary.csv',['case',*(k+'_us' for k in variants),*ratio_cols,'mae','max',
                        *(k+'_extra_bytes' for k in variants)],rows)
    print(f'PASS {len(rows)} cases, {rounds} rounds, {len(variants)} builds')
    for j in range(0,len(variants),2):
        print(variants[j+1], 'faster in', sum(r[j+1]>r[j+2] for r in rows), 'cases')


if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('root', type=Path)
    p.add_argument('out', type=Path)
    p.add_argument('--rounds', type=int, required=True)
    p.add_argument('--neon', action='store_true')
    p.add_argument('--cpu', action='store_true')
    a = p.parse_args()
    if a.rounds<1:
        p.error('rounds must be positive')
    reduce_board(a.root, a.out, a.rounds, a.neon, a.cpu)
