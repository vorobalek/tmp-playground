"""Synthetic registry builder. It never writes a plaintext catalog or fingerprint file."""
import base64, hashlib, hmac, random, struct
from pathlib import Path
MASK=(1<<64)-1
KEY=b'benchmark-only-hmac-key-v2'

def mix(x):
    x^=x>>30;x=(x*0xbf58476d1ce4e5b9)&MASK
    x^=x>>27;x=(x*0x94d049bb133111eb)&MASK
    return x^(x>>31)

def fingerprint(b,base):
    h=0
    for c in b:h=(h*base+c)&MASK
    return h

def registry(patterns,plan):
    """The fingerprint-only registry contains aggregate WM shifts, never plaintext anchors.
    AC is a separate experimental plaintext control."""
    if plan['algorithm']=='ac':
        return b'ACS2'+struct.pack('<I',len(patterns))+b''.join(struct.pack('<I',len(s))+s for s in patterns)
    w,base,q,slots=tuple(plan[k] for k in ['anchor_bytes','base','wm_block_bytes','wm_slots'])
    if any(len(s)<w for s in patterns):raise ValueError('shorter secret: declare minimum length in engine plan')
    out=bytearray(b'RKS2'+struct.pack('<IIQIQI',len(patterns),w,base,q,slots,len(KEY))+KEY)
    for s in patterns:out.extend(struct.pack('<QI32s',fingerprint(s[:w],base),len(s),hmac.digest(KEY,s,'sha256')))
    if q:
        shifts=bytearray([w-q+1])*slots
        mask=slots-1;default=w-q
        for s in patterns:
            for j in range(w-q+1):
                k=mix(int.from_bytes(s[j:j+q],'little'))&mask
                step=default-j
                if step<shifts[k]:shifts[k]=step
        out.extend(shifts)
    return out

def tokens(count):
    ts=[base64.urlsafe_b64encode(hashlib.sha256(f'fixture-secret-{i}'.encode()).digest())[:(24,32,40)[i%3]] for i in range(count)]
    ts[1]=ts[0][:16]+ts[1][16:]
    return ts

def generate(path,count,mib=128):
    if count<10000:raise ValueError('benchmark requires >=10k synthetic secrets; use test.py for small inputs')
    ts=tokens(count);n=mib*1024*1024
    rng=random.Random(73456)
    alphabet=b'ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_{}();= \n./"'
    data=bytearray(rng.randbytes(n).translate(bytes(alphabet[i%len(alphabet)] for i in range(256))))
    boundaries=[(n-15)*j//8-4 for j in range(1,8)]
    injected=[(0,0),(128,1)]
    for j in range(100):
        pos=1024+(n-4096)*j//100
        if any(abs(pos-b)<64 for b in boundaries):pos+=128
        injected.append((pos,j*97+2))
    injected.extend((p,9701+i) for i,p in enumerate(boundaries))
    injected.append((n-len(ts[9999]),9999))
    ranges=sorted((p,p+len(ts[i])) for p,i in injected)
    assert all(a[1]<=b[0] for a,b in zip(ranges,ranges[1:]))
    for pos,i in injected:data[pos:pos+len(ts[i])]=ts[i]
    pos=n-512;data[pos:pos+len(ts[0])]=ts[0][:16]+b'!'*(len(ts[0])-16)
    Path(path).parent.mkdir(exist_ok=True,parents=True)
    Path(path).write_bytes(data)
    return ts,{'bytes':n,'secrets':count,'hits':len(injected),'checksum':sum(p*1000003+i for p,i in injected)&MASK,'data_sha256':hashlib.sha256(data).hexdigest()}

def reference(patterns,data):
    result=[]
    for i,p in enumerate(patterns):
        start=0
        while (j:=data.find(p,start))!=-1:
            result.append((j,i));start=j+1
    return {'hits':len(result),'checksum':sum(p*1000003+i for p,i in result)&MASK}
