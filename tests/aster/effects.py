"""Exercise style parsing, node submission and rendering through the view demo."""
import argparse
import csv
import tempfile
from pathlib import Path
from examples import capture

modes = ('multiply screen overlay darken lighten plus-lighter color-dodge color-burn '
         'hard-light soft-light difference exclusion hue saturation color luminosity').split()


def page(style):
    return f"""<!doctype html><html><head><style>
    body {{ margin:0; background:#2878ab }}
    div {{ position:absolute; top:16px; left:16px; width:192px; height:80px; }}
    .base {{ background:#505075; width:96px; }}
    .subject {{ border-radius:12px; background:#e55e35; {style} }}
    </style></head><body><div class="base"></div><div class="subject"></div></body></html>"""


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ('roman', 'cairo', 'out'):
        parser.add_argument('--'+key, type=lambda x: Path(x).resolve(), required=True)
    args = parser.parse_args()
    cases = {'plain': '', 'transparent': 'background:transparent'}
    cases.update((mode, 'mix-blend-mode:'+mode) for mode in modes)
    cases.update(perspective='transform:perspective(240px) rotateY(30deg)',
                 backdrop='background:transparent;backdrop-filter:blur(3px) brightness(1.2)')
    for op in ('contrast(1.5)', 'invert(0.6)', 'grayscale(0.8)', 'hue-rotate(58deg)',
               'saturate(0.4)', 'sepia(0.7)', 'invert(1) opacity(0.6)'):
        name = 'backdrop_' + op.split('(')[0]
        if 'opacity' in op:
            name = 'backdrop_opacity'
        cases[name] = 'background:transparent;backdrop-filter:' + op
    failures = []
    with tempfile.TemporaryDirectory() as temp, args.out.open('w') as stream:
        root = Path(temp)
        app = root/'app'
        app.mkdir()
        writer = csv.writer(stream, lineterminator='\n')
        writer.writerow(['case','cairo_changed_pixels','roman_changed_pixels','mae','max'])
        baseline = {}
        for name, style in cases.items():
            (app/'index.html').write_text(page(style))
            frames = []
            for backend in ('cairo', 'roman'):
                status, data = capture(getattr(args,backend),backend,app,root/(name+backend+'.argb'),'224x112',8)
                if status != ['ok','0'] or not data:
                    raise RuntimeError((name,backend,status))
                frames.append(data)
            if name in ('plain','transparent'):
                baseline[name] = frames
                continue
            ref = baseline['transparent' if name.startswith('backdrop') else 'plain']
            changes = [sum(x!=y for x,y in zip(memoryview(a).cast('I'),memoryview(b).cast('I')))
                       for a,b in zip(frames,ref)]
            err = bytes(abs(x-y) for x,y in zip(*frames))
            mae = sum(err)/len(err)
            writer.writerow([name,*changes,round(mae,5),max(err)])
            if min(changes)==0 or mae>0.5 or max(err)>24:
                failures.append(name)
    if failures:
        raise SystemExit('Check '+', '.join(failures))
    print(f'PASS {len(cases)-2} CSS effects against Cairo and against the unstyled control')


if __name__ == '__main__':
    main()
