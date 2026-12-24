"""Measure Python serialization separately from native construction."""
import hmac, io, json, statistics, struct, time
from pathlib import Path
from fixture import generate, rh, WINDOW, KEY

d=Path('build/preparation')
_,index,patterns=generate(d,1)
tokens=[raw[:n] for n,raw in struct.iter_unpack('<B43s',patterns)]

def rk():
    with io.BytesIO() as f:
        for token in tokens:
            f.write(struct.pack('<QI32s',rh(token[:WINDOW]),len(token),hmac.digest(KEY,token,'sha256')))
        return f.getvalue()

def ac():
    return b''.join(struct.pack('<B43s',len(t),t) for t in tokens)

samples={'rk':[],'ac':[]}
for i in range(12):
    for func,expected in [(rk,index),(ac,patterns)]:
        start=time.perf_counter()
        raw=func()
        elapsed=time.perf_counter()-start
        assert raw==expected
        if i>=2:samples[func.__name__].append(elapsed)
for name,values in samples.items():
    print(name,'median ms',statistics.median(values)*1000)
(d/'seconds.json').write_text(json.dumps(samples,indent=2))
