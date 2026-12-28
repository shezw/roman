"""Collect timing and raw frames from an already running Roman benchmark image."""
import argparse
import csv
import re
import time
import zlib
from pathlib import Path

import serial


def capture(port, label, out, rounds, cycles):
    frames = out / (label+'-frames')
    frames.mkdir(exist_ok=True, parents=True)
    with serial.Serial(port, 115200, timeout=1) as link:
        link.reset_input_buffer()
        link.write(b'\nstatus\n')
        status = link.read_until()
        if not status.startswith(b'STATUS,'):
            status = link.read_until()
        if not status.startswith(f'STATUS,{label},esp32s3,'.encode()):
            raise RuntimeError(f'Wrong image or no status: {status!r}')
        print(status.decode().strip(), flush=True)
        (out / (label+'.log')).write_bytes(status)
        checksums = {}
        samples = {}
        for count in (rounds, 0):
            # The untimed frame pass uses the same number of iterations per case.
            # Wait for the board to finish draining DONE before the next command.
            time.sleep(0.15)
            link.write(f'\nbench {count} {cycles}\n'.encode())
            link.flush()
            if not count:
                # Some USB UARTs return from tcdrain before the last bytes leave the bridge.
                time.sleep(0.12)
                link.timeout = 6
                link.baudrate = 921600
            done = f'DONE,{label},{count},{cycles}'
            deadline = time.monotonic()+90
            while time.monotonic()<deadline:
                line = link.readline().decode('ascii', errors='replace').strip()
                if line==done:
                    break
                if not line:
                    continue
                if line.startswith('STACK,'):
                    with (out / (label+'.log')).open('a') as f:
                        print(count, line, file=f)
                    print(line,flush=True)
                    continue
                if not line.startswith('RESULT,'):
                    raise RuntimeError(f'Unexpected serial data: {line[:150]}')
                _, i, case, us, peak, allocs, length, crc = line.split(',')
                i, length = int(i), int(length)
                if not re.fullmatch('[a-z0-9_]+',case) or length not in (192*112,192*112*4):
                    raise ValueError(line)
                if count:
                    if not 1<=i<=count:
                        raise ValueError(line)
                    samples.setdefault(i, []).append((case, us, peak, allocs))
                    if len(samples[i]) == 62:
                        print(f"{label} round {i} complete", flush=True)
                    if checksums.setdefault(case,crc)!=crc:
                        raise ValueError(f'{case}: varying pixels')
                else:
                    if i!=0 or checksums.pop(case)!=crc:
                        raise ValueError(f'{case}: capture differs from timed output')
                    data = link.read(length)
                    if len(data)!=length or zlib.crc32(data)!=int(crc,16):
                        raise ValueError(f'{case}: short frame or UART corruption')
                    (frames / (case+'.bin')).write_bytes(data)
                deadline = time.monotonic()+90
            else:
                raise TimeoutError(f'Missing {done}')
            if count:
                for i in range(1,rounds+1):
                    rows = samples[i]
                    if len(rows)!=62 or len({r[0] for r in rows})!=62:
                        raise ValueError(f'Incomplete round {i}')
                    with (out/f'{label}-{i}.csv').open('w',newline='') as f:
                        csv.writer(f,lineterminator='\n').writerows(rows)
                with (out/f'{label}-crc.txt').open('w') as f:
                    for name, crc in checksums.items():
                        print(name, crc, file=f)
                print(f'{label}: {rounds} timing rounds complete', flush=True)
            elif checksums:
                raise ValueError('Missing frames')
    print(f'{label}: frames verified')


if __name__ == '__main__':
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('port')
    p.add_argument('label',choices=['roman','cairo'])
    p.add_argument('out',type=Path)
    p.add_argument('--rounds',type=int,default=5)
    p.add_argument('--cycles',type=int,default=3)
    a = p.parse_args()
    if not (1<=a.rounds<=31 and 1<=a.cycles<=128):
        p.error('Use 1–31 rounds and 1–128 cycles')
    capture(a.port,a.label,a.out,a.rounds,a.cycles)
