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
    bits,probes=plan['wm_shift_bits'],plan['wm_probes']
    out=bytearray(b'RKS3'+struct.pack('<IIQIQIII',len(patterns),w,base,q,slots,bits,probes,len(KEY))+KEY)
    for s in patterns:out.extend(struct.pack('<QI32s',fingerprint(s[:w],base),len(s),hmac.digest(KEY,s,'sha256')))
    if q:
        maximum=w-q+1
        levels=(1<<bits)-1
        decode=[min(c,maximum) if maximum<=levels else (maximum if c else 0) if levels==1 else (1+(c-1)*(maximum-1)//(levels-1) if c else 0) for c in range(levels+1)]
        # Canonical encoding rounds down. With 1 bit this is an inverted Bloom membership filter.
        encode=[max(c for c in range(levels+1) if decode[c]<=v and (maximum>levels or c<=maximum)) for v in range(maximum+1)]
        per_byte=8//bits
        initial=sum(encode[maximum]<<(bits*j) for j in range(per_byte))
        shifts=bytearray([initial])*((slots*bits+7)//8)
        mask=slots-1
        for s in patterns:
            for j in range(maximum):
                h=mix(int.from_bytes(s[j:j+q],'little'))
                step=(h>>32)|1
                code=encode[maximum-1-j]
                for probe in range(probes):
                    k=(h+probe*step)&mask
                    byte=k//per_byte
                    off=(k%per_byte)*bits
                    old=shifts[byte]
                    if code<(old>>off)&levels:
                        shifts[byte]=(old&~(levels<<off))|(code<<off)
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
