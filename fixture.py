"""Generate only artificial data; files contain no real credentials."""
import io, base64, hashlib, hmac, json, random, struct, sys
from pathlib import Path
COUNT, WINDOW, BASE = 10_000, 16, 131
MASK = (1 << 64) - 1
KEY = b'benchmark-only-hmac-key-v1'

def rh(data):
    v = 0
    for c in data:
        v = (v * BASE + c) & MASK
    return v

def generate(out, mib=128, shards=8, overlap=False):
    out = Path(out)
    out.mkdir(parents=True, exist_ok=True)
    n = mib * 1024 * 1024
    rng = random.Random(73456)
    alphabet = b'ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_{}();= \n./"'
    data = bytearray(rng.randbytes(n).translate(bytes(alphabet[i % len(alphabet)] for i in range(256))))
    tokens = [base64.urlsafe_b64encode(hashlib.sha256(f'fixture-secret-{i}'.encode()).digest())[:(24,32,40)[i%3]] for i in range(COUNT)]
    # Exercise same-anchor linked list and different verification lengths.
    tokens[1] = tokens[0][:WINDOW] + tokens[1][WINDOW:]
    if overlap:
        # Nested, shifted and suffix matches in a single run of 48 bytes.
        tokens[9500:9503]=[b'A'*24,b'A'*32,b'A'*40]
    with io.BytesIO() as f:
        for token in tokens:
            f.write(struct.pack('<QI32s', rh(token[:WINDOW]), len(token), hmac.digest(KEY, token, 'sha256')))
        index = f.getvalue()
    # Exact matches at byte 0, middle positions, and the last possible byte.
    injected = [(0, 0), (128, 1)]
    boundary_positions=[(n-15)*j//shards-4 for j in range(1,shards)]
    for j in range(100):
        pos=1024+(n-4096)*j//100
        if any(abs(pos-b)<64 for b in boundary_positions): pos+=128
        injected.append((pos, (j*97+2)%COUNT))
    # Matches straddle common shard boundaries; ownership always follows start offset.
    # Leave sufficient distance from the evenly distributed injections.
    for j in range(1,shards):
        if overlap and j*2==shards: continue
        injected.append(((n-15)*j//shards-4, 9700+j))
    injected.append((n-len(tokens[COUNT-1]),COUNT-1))
    ranges=sorted((pos,pos+len(tokens[idx])) for pos,idx in injected)
    assert all(a[1]<=b[0] for a,b in zip(ranges,ranges[1:])), 'injected tokens overlap'
    for pos, idx in injected:
        data[pos:pos+len(tokens[idx])] = tokens[idx]
    # One candidate with a valid anchor but deliberately invalid full HMAC.
    pos = n-512
    data[pos:pos+len(tokens[0])] = tokens[0][:WINDOW] + b'!'*(len(tokens[0])-WINDOW)
    extra=[]
    if overlap:
        pos=(n-15)//2-20
        assert all(pos+48<=a or b<=pos for a,b in ranges)
        data[pos:pos+48]=b'A'*48
        extra=[(pos+j,i) for i in range(9500,9503) for j in range(49-len(tokens[i]))]
    (out / 'data.bin').write_bytes(data)
    expected = {'bytes': n, 'secrets': COUNT, 'hits': len(injected)+len(extra), 'candidates': len(injected)+4+(99 if overlap else 0),
                'checksum': sum((p*1000003 + i) for p,i in injected+extra) & MASK}
    (out/'expected.json').write_text(json.dumps(expected,indent=2)+'\n')
    return expected, index, b"".join(struct.pack("<B43s",len(t),t) for t in tokens)

if __name__ == '__main__':
    print(generate(sys.argv[1],int(sys.argv[2]) if len(sys.argv)>2 else 128)[0])
