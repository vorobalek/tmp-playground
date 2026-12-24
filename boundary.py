"""Run after run.py builds all engines."""
import os
from pathlib import Path
import subprocess
import fixture

ext='.exe' if os.name=='nt' else ''
engines=[['build/cpp'+ext],['build/rust'+ext],['dotnet','build/cs/Bench.dll']]
for overlap in (False,True):
    d=Path('build/boundary')
    expected,index,patterns=fixture.generate(d,4,32,overlap)
    print('overlap',overlap,expected)
    for engine in engines:
        for layout in ['flat','packed','compact','dense']:
            ac=layout in ('compact','dense')
            for n in [1,2,4,8,16,32]:
                cmd=engine+[str(d/'data.bin'),'-','1','0',str(n),layout]
                out=subprocess.check_output(cmd,input=patterns if ac else index)
                counts=list(map(int,out.splitlines()[-1].split()[2:]))
                if counts!=[0 if ac else expected['candidates'],expected['hits'],expected['checksum']]:
                    raise RuntimeError((cmd,counts,expected))
            print(engine,layout,'OK')
