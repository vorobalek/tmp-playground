import json,os,subprocess,statistics,itertools,random
from pathlib import Path
from fixture import generate
import win_cpu
assert win_cpu.current_mask()==2**32-1
d=Path('build/fixture')
expected,index,patterns=generate(d,128)
commands={'cpp':['build/cpp.exe'],'rust':['build/rust.exe'],'csharp':['dotnet','build/cs/Bench.dll']}
env=dict(os.environ,DOTNET_TieredCompilation='0',DOTNET_CLI_TELEMETRY_OPTOUT='1')
order=list(itertools.product(commands,['flat','packed','compact','dense']))
rng=random.Random(9950)
results=[]
for block in range(5):
    rng.shuffle(order)
    for lang,layout in order:
        cmd=commands[lang]+[str(d/'data.bin'),'-','5','2','32',layout]
        ac=layout in ("compact","dense")
        lines=subprocess.check_output(cmd,env=env,input=patterns if ac else index).decode().splitlines()
        meta=lines.pop(0).split()
        assert len(lines)==7
        samples=[]
        for line in lines:
            kind,seconds,*counts=line.split()
            assert list(map(int,counts))==[0 if ac else expected['candidates'],expected['hits'],expected['checksum']]
            if kind=='sample': samples.append(128/float(seconds))
        assert len(samples)==5
        results.append(dict(build_seconds=float(meta[1]),block=block,language=lang,layout=layout,mib_s=samples))
Path('build/recheck.json').write_text(json.dumps(results,indent=2))
for l,t in sorted(order):
    rows=[r['mib_s'] for r in results if (r['language'],r['layout'])==(l,t)]
    print(l,t,round(statistics.median(sum(rows,[])),2),[round(statistics.median(r)) for r in rows])
