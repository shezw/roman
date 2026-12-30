"""Build the stock Aster pair and an isolated ARMv7 NEON experiment. Never modifies vendor sources."""
import argparse
import shlex
import shutil
import subprocess as sp
import sys
from pathlib import Path

here = Path(__file__).resolve().parent


def replace(path, old, new):
    data = path.read_text()
    if data.count(old)!=1:
        raise ValueError(f'{path}: expected exactly one {old!r}')
    path.write_text(data.replace(old,new))


def build_neon(args):
    work = args.out/'neon'
    work.mkdir(exist_ok=False)
    # Aster normally forces a C allocator header into every file, including .S.
    pix = work/'pixman'
    shutil.copytree(args.cairo/'deps/cairo/aster-source/subprojects/pixman', pix)
    redirect = args.aster/'src/graphics/allocator_redirect.h'
    wrapper = work/'asm.h'
    wrapper.write_text(f'#ifndef __ASSEMBLER__\n#include "{redirect}"\n#endif\n')
    replace(pix/'pixman/meson.build', str(redirect), str(wrapper))
    # Aster's fixed chain bypasses the upstream CPU detector. A7 here supports NEON.
    noop = '        next = _pixman_implementation_create_noop(imp);'
    replace(pix/'pixman/pixman-implementation.c', noop, '''#ifdef USE_ARM_NEON
        next = _pixman_implementation_create_arm_neon(imp);
        if (next) imp = next;
#endif
'''+noop)
    build = work/'build'
    sp.run(['meson','setup',build,pix,'--buildtype=release','--default-library=static',
            '--wrap-mode=nodownload','-Dauto_features=disabled','-Dneon=enabled','-Dtls=enabled',
            '-Dc_args=["-O3", "-fno-math-errno", "-ffunction-sections", "-fdata-sections", "-DCAIRO_NO_MUTEX=1"]',
            '--cross-file',args.meson_cross],check=True)
    sp.run(['ninja','-C',build,'pixman/libpixman-1.a'],check=True)
    # Roman now enables ARMv7 NEON natively in src/roman.c + src/platform/neon.h.
    for name in ('cairo','roman'):
        runtime = getattr(args,name)/'runtime'
        rules = runtime/'CMakeFiles'
        cmd = shlex.split((rules/'aster_graphics_test.dir/link.txt').read_text())
        idx = cmd.index('-o')
        cmd[idx-1] = args.out/(name+'.o')
        cmd[idx+1] = args.out/('fast'+name)
        if name=='cairo':
            cmd[cmd.index('../deps/cairo/aster-build/subprojects/pixman/pixman/libpixman-1.a')] = build/'pixman/libpixman-1.a'
        sp.run(cmd,cwd=runtime,check=True)


if __name__=='__main__':
    p = argparse.ArgumentParser(description=__doc__)
    for name in ['aster','cairo','roman','out','meson-cross']:
        p.add_argument('--'+name, type=lambda x:Path(x).resolve(), required=True)
    a = p.parse_args()
    sp.run([sys.executable,'-B',here/'bench.py','--build-only','--aster',a.aster,'--cairo',a.cairo,
            '--roman',a.roman,'--out',a.out],check=True)
    build_neon(a)
