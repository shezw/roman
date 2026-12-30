"""Compare the same Aster entry points using unmodified CMake link flags."""
from pathlib import Path
from pixels import tolerance
import argparse,csv,subprocess as sp,shlex,statistics,random
here=Path(__file__).resolve().parent
p=argparse.ArgumentParser()
for x in ['aster','roman','cairo','legacy','out']:
    p.add_argument('--'+x,type=lambda v:Path(v).resolve(),required=x!='legacy')
p.add_argument('--rounds',type=int,default=9)
p.add_argument('--cycles',type=int,default=40)
p.add_argument('--skip-build',action='store_true')
p.add_argument('--build-only',action='store_true',help='Produce binaries for a separate target runner')
p.add_argument('--baseline',type=lambda x:Path(x).resolve(),
               help='Roman benchmark executable from a previous run, requiring identical output')
a=p.parse_args()
if min(a.rounds,a.cycles)<1:p.error('rounds and cycles must be positive')
a.out.mkdir(parents=True,exist_ok=True)
if a.baseline and (not a.baseline.is_file() or a.baseline.parent==a.out):
    p.error('use an existing baseline executable in a separate output directory')
def flags(k):
    return shlex.split(' '.join(x.split(' = ')[1] for x in (k/'flags.make').read_text().splitlines() if x.startswith(('C_FLAGS = ','C_DEFINES = ','C_INCLUDES = '))))
def build(tag,base):
    d=base/'runtime'
    t=d/'CMakeFiles/aster_graphics_test.dir'
    cmd=shlex.split((t/'link.txt').read_text())
    idx=cmd.index('-o')
    obj=a.out/(tag+'.o')
    # Clang's target and sysroot are in the CMake rule, outside flags.make.
    toolchain=[s for s in cmd[:idx] if s.startswith(('--target=','--sysroot=','--gcc-toolchain='))]
    compiler=next(line.split(' with ',1)[1] for line in (t/'flags.make').read_text().splitlines()
                  if line.startswith('# compile C with '))
    cc=[compiler,*toolchain,*flags(t),'-I'+str(a.aster/'tests'),'-I'+str(a.aster/'src'),'-I'+str(a.aster/'src/graphics'),
        '-DBACKEND='+('ASTER_CAIRO' if tag=='cairo' else 'ASTER_ROMAN')]
    if tag=='legacy':cc+=['-DOLD_PIXMAN']
    sp.run(cc+['-c',here/'aster.c','-o',obj],cwd=d,check=True)
    cmd[idx-1]=obj
    cmd[idx+1]=a.out/tag
    if tag=='scalar':
        core=d/'CMakeFiles/roman_core.dir'
        o=a.out/'scalar-core.o'
        amalg=here.parent/'dist/roman_amalgamation.c'
        sp.run([compiler,*toolchain,*flags(core),'-DROMAN_FORCE_SCALAR=1','-I'+str(here.parent/'dist'),'-c',amalg,'-o',o],cwd=d,check=True)
        cmd.insert(idx-1,o)
    sp.run(cmd,cwd=d,check=True)
tags=['cairo','legacy','scalar','roman']
active=[tag for tag in tags if tag!='legacy' or a.legacy]
for tag in active:
    if not a.skip_build:build(tag,getattr(a,tag,a.roman))
if a.build_only:raise SystemExit(0)
if a.baseline:
    active.append('baseline')
rng=random.Random(123)
times={}
with (a.out/'samples.csv').open('w') as f:
    trace=csv.writer(f,lineterminator='\n')
    trace.writerow(['round','variant','case','us','extra_peak_bytes','allocs'])
    for i in range(a.rounds):
        order=active.copy()
        rng.shuffle(order)
        for tag in order:
            out=a.out/(tag+'-frames')
            out.mkdir(exist_ok=True)
            exe=a.baseline if tag=='baseline' else a.out/tag
            rows=sp.check_output([exe,out,str(a.cycles)],text=True).splitlines()
            for name,time,peak,calls in csv.reader(rows):
                trace.writerow([i,tag,name,time,peak,calls])
                times.setdefault(name,{}).setdefault(tag,[]).append((float(time),int(peak),float(calls)))
failures=[]
def pixels(tag,name):
    return (a.out/(tag+'-frames')/(name+'.bin')).read_bytes()
with (a.out/'summary.csv').open('w') as f:
    w=csv.writer(f,lineterminator='\n')
    previous=['baseline_us','baseline_over_roman','baseline_extra_bytes'] if a.baseline else []
    w.writerow(['case',*[tag+'_us' for tag in tags],'cairo_over_roman','legacy_over_roman','scalar_over_roman',
                'cairo_mae','cairo_max','legacy_mae','legacy_max',*[tag+'_extra_bytes' for tag in tags],*previous])
    for name,variants in times.items():
        med=[statistics.median(t[0] for t in variants[tag]) if tag in variants else None for tag in tags]
        row=[name,*med,*[round(t/med[-1],3) if t else None for t in med[:-1]]]
        ref=pixels('roman',name)
        if not ref or ref!=pixels('scalar',name):
            failures.append(f'{name}: acceleration differs from scalar')
        for tag in ('roman','scalar','cairo'):
            if len(variants.get(tag,[]))!=a.rounds:failures.append(f'{name}: missing samples for {tag}')
        for tag in tags[:2]:
            if tag not in variants:row.extend([None,None]);continue
            old=pixels(tag,name)
            if len(old)!=len(ref):raise ValueError(f"{name}: frame size mismatch")
            err=bytes(abs(x-y) for x,y in zip(old,ref))
            mean,worst=sum(err)/len(err),max(err)
            row.extend([round(mean,5),worst])
            limit,avg=tolerance(name)
            if tag=='cairo' and (worst>limit or mean>avg):
                failures.append(f'{name}: error max {worst}, mean {mean:.5f}')
        row.extend([max(t[1] for t in variants[tag]) if tag in variants else None for tag in tags])
        if a.baseline:
            samples=variants.get('baseline',[])
            if len(samples)!=a.rounds or ref!=pixels('baseline',name):
                failures.append(f'{name}: output differs from baseline or missing samples')
            else:
                elapsed=statistics.median(v[0] for v in samples)
                row.extend([elapsed,round(elapsed/med[-1],3),max(v[1] for v in samples)])
        w.writerow(row)

if failures:raise SystemExit('\n'.join(failures))
print(f'PASS {len(times)} cases, {a.rounds} rounds, {len(active)} builds')
