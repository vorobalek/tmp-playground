"""Produce isolated builds with compile-time dimensions for all languages."""
from pathlib import Path
import argparse,sys,subprocess
ROOT=Path(__file__).resolve().parent

def configure(n,slots=None):
    if not 10000<=n<=1000000:raise ValueError(n)
    cap=1<<(2*n-1).bit_length()
    if slots is not None:
        if slots<2*n or slots>(1<<26) or slots&(slots-1):raise ValueError(slots)
        cap=slots
    path=ROOT/'build'/(str(n) if slots is None else f'{n}-{slots}')
    (path/'csharp').mkdir(parents=True,exist_ok=True)
    for rel in ['engine.cpp','engine.rs','ac.hpp','ac.rs','csharp/Program.cs','csharp/AC.cs','csharp/Bench.csproj','win_cpu.py','run.py','fixture.py','boundary.py','prepare.py','recheck.py']:
        s=(ROOT/rel).read_text()
        if rel in ['engine.cpp','engine.rs','csharp/Program.cs']:
            s=s.replace('=10000;',f'={n};').replace('=10000,',f'={n},').replace('=32768;',f'={cap};')
            if n>65535:
                s=s.replace('slot>>16','slot>>20').replace('tag<<16','tag<<20').replace('slot&65535','slot&1048575').replace('m>>48','m>>52')
        if rel=='fixture.py':
            s=s.replace('10_000, 16',f'{n}, 16').replace('tokens[COUNT-1]),COUNT-1','tokens[9999]),9999')
            s=s.replace('    ranges=','    if shards==32 and COUNT>65536:\n        injected.extend([(256,65535),(384,COUNT-1)])\n    ranges=')
        if rel=='csharp/AC.cs':
            s=s.replace('int Size => 1024+','long Size => 1024L+').replace('4*(Rows*65','4L*(Rows*65L')
        if rel=='csharp/Program.cs':s=s.replace('int size=autom','long size=autom')
        (path/rel).write_text(s)
    return path

if __name__=='__main__':
    p=argparse.ArgumentParser()
    p.add_argument('--secrets',type=int,required=True)
    p.add_argument('--slots',type=int)
    a,extra=p.parse_known_args()
    path=configure(a.secrets,a.slots)
    sys.exit(subprocess.call([sys.executable,str(path/'run.py'),*extra]))
