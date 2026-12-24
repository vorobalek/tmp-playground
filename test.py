"""Reference tests including arbitrary binary inputs, collisions, overlapping matches and short secrets."""
import argparse,random,tempfile
from pathlib import Path
from fixture import registry,reference
from run import compile_engine,get_plan,execute,EXE
def check(exe,path,patterns,data,extra=()):
    path.write_bytes(data);expected=reference(patterns,data)
    common=['--secret-count',str(len(patterns)),'--min-secret-bytes',str(min(map(len,patterns))),'--anchor-bytes','16','--hyperthreading','on']
    cases=[['--algorithm','rk'],['--algorithm','rk','--index-layout','flat'],['--algorithm','rk','--index-layout','bitmap'],
           ['--algorithm','rk-filter','--index-layout','bitmap'],['--algorithm','wm','--index-layout','bitmap'],
           ['--algorithm','rk-filter','--filter-words','1','--filter-probes','8'],
           ['--algorithm','rk-filter','--filter-probes','1'],
           ['--algorithm','wm','--wm-block-bytes','5','--wm-slots','2'],
           ['--algorithm','wm','--wm-block-bytes','8'],
           ['--algorithm','wm','--wm-block-bytes','1','--wm-shift-bits','4'],
           ['--algorithm','ac','--ac-layout','compact'],
           ['--algorithm','ac','--ac-layout','dense'],['--algorithm','ac','--ac-dense-depth','1']]
    for bits in (1,2,4,8):
        for probes in (1,2,4):
            cases.append(['--algorithm','wm','--index-layout','bitmap','--wm-shift-bits',str(bits),
                          '--wm-probes',str(probes),'--wm-slots','16'])
    for mode in cases:
        for workers in [1,4]:
            args=common+mode+['--core-limit',str(workers)]+list(extra)
            plan=get_plan(exe,args);blob=registry(patterns,plan)
            ret,_,_,rows,_=execute(exe,args+['--input',str(path)],blob)
            assert ret['workers']>=1 and len(rows)==1
            assert all(rows[0][k]==expected[k] for k in expected),(mode,workers,rows[0],expected)
    return len(cases)*2
def main():
    p=argparse.ArgumentParser();p.add_argument('--sanitize',action='store_true');p.add_argument('--skip-build',action='store_true');a=p.parse_args()
    exe=EXE if a.skip_build else compile_engine(a.sanitize);rng=random.Random(42)
    with tempfile.TemporaryDirectory() as d:
        path=Path(d)/'data.bin'
        data=rng.randbytes(32768)
        cases=[
            ([b'A'*16,b'A'*20,b'A'*24,b'A'*16,b'BC'*10],b'!'*31+b'A'*90+b'BC'*18+b'A'*20),
            ([bytes([i]) for i in range(256)]+[b'\x00\xff',b'\xff\x00',b'\x00\x00'],bytes(range(256))*3+b'\x00\xff\x00\x00'),
            ([data[i:i+16+(i%12)] for i in range(0,30000,137)]+[b'x'*40],data),
            ([b'abc',b'abcde',b'cde',b'xx'],b'abcd'),
            ([b'abc'],b''),
            ([b'abc'],b'a'),
            ([b'abcd',b'bcda',b'aaaa',b'cccc',b'abcd'],b'abcd'*20+b'aaaa'*4+b'cccc'*4),
        ]
        count=0
        for patterns,data in cases:count+=check(exe,path,patterns,data)
        # Force base-3 polynomial collisions in short anchors and excessive shift-table collisions.
        patterns=[b'ABCDEF',b'BCDEFG',b'AAAAAA',b'@DAAAA',b'AAAAAA']
        count+=check(exe,path,patterns,b'ABCDEFBCDEFGAAAAAA@DAAAA'*20,('--base','3'))
    print(f'CORRECTNESS {count} configurations passed',flush=True)
if __name__=='__main__':main()
