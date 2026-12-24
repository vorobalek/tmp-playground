"""Windows large-index matrix. Single construction per process; CPU mask
set and checked by the parent before releasing each timed group."""
import argparse,ctypes as ct,sys,os,json,subprocess,statistics,time,hashlib,random
from pathlib import Path
import scale,win_cpu
from scale import ROOT

def batch_sources(d):
    for lang,src in [('cpp','engine.cpp'),('rust','engine.rs'),('csharp','csharp/Program.cs')]:
        p=d/src
        s=p.read_text()
        if lang=='cpp':
            s=s.replace('    for(int i=-warm;', '''    while(std::cin>>workers>>warm>>repeats){
    if(workers<1||repeats<1||warm<0) return 2;
    for(int i=-warm;''')
            s=s.rstrip()[:-1]+'''        std::cout.flush();
    }
}
'''
        if lang=='rust':
            s=s.replace('let mut raw=Vec::new();','let mut raw=vec![0u8;COUNT*44];').replace('read_to_end','read_exact')
            s=s.replace('    for i in -warm..repeats {','''    use std::io::Write;
    loop {
        std::io::stdout().flush().unwrap();
        let mut line=String::new();
        if std::io::stdin().read_line(&mut line).unwrap()==0 {break;}
        let mut values=line.split_whitespace();
        let workers:usize=values.next().unwrap().parse().unwrap();
        let warm:i32=values.next().unwrap().parse().unwrap();
        let repeats:i32=values.next().unwrap().parse().unwrap();
        assert!(workers>0 && warm>=0 && repeats>0);
    for i in -warm..repeats {''')+'}\n'
        if lang=='csharp':
            s=s.replace('        for(int i=-warm;', '''        while(Console.ReadLine() is string line){
            var fields=line.Split(' ');
            workers=int.Parse(fields[0]);warm=int.Parse(fields[1]);repeats=int.Parse(fields[2]);
            if(workers<1||warm<0||repeats<1)return 2;
        for(int i=-warm;''').replace('        return 0;','        }\n        return 0;')
        p.write_text(s)

def compile_all(d,langs):
    out=d/'batch'
    out.mkdir(exist_ok=True)
    for lang in langs:
        cmd={'cpp':['g++','-O3','-march=native','-DNDEBUG','-std=c++20','-pthread','engine.cpp','-lcrypto','-o','batch/cpp.exe'],
             'rust':['rustc','--edition=2021','-C','opt-level=3','-C','target-cpu=native','-C','overflow-checks=off','engine.rs','-o','batch/rust.exe'],
             'csharp':['dotnet','build','csharp/Bench.csproj','-c','Release','-o','batch/cs']}[lang]
        subprocess.run(cmd,cwd=d,check=True)

def pin(proc,ids):
    k=win_cpu.kernel
    handle=ct.c_void_p(int(proc._handle))
    mask=sum(1<<i for i in ids)
    allowed,system=ct.c_size_t(),ct.c_size_t()
    if not k.SetProcessAffinityMask(handle,ct.c_size_t(mask)) or not k.GetProcessAffinityMask(handle,ct.byref(allowed),ct.byref(system)) or allowed.value!=mask:
        raise ct.WinError(ct.get_last_error())

def main():
    p=argparse.ArgumentParser()
    p.add_argument('--secrets',type=int,required=True)
    p.add_argument('--output',type=Path,required=True)
    p.add_argument('--languages',nargs='+',default=['cpp','rust','csharp'])
    p.add_argument('--layouts',nargs='+',default=['flat','packed','compact','dense'])
    p.add_argument('--workers',nargs='+',type=int)
    p.add_argument('--core-limit',type=int)
    p.add_argument('--hyperthreading',choices=['on','off'])
    p.add_argument('--paired-smt',action='store_true')
    p.add_argument('--boundary',action='store_true')
    p.add_argument('--overlap',action='store_true')
    p.add_argument('--mib',type=int,default=128)
    p.add_argument('--warmup',type=int,default=2)
    p.add_argument('--repeats',type=int,default=7)
    p.add_argument('--confirm',action='store_true')
    p.add_argument('--built',action='store_true')
    p.add_argument('--slots',type=int)
    a=p.parse_args()
    d=ROOT/'build'/(str(a.secrets) if a.slots is None else f'{a.secrets}-{a.slots}')
    if not a.built:
        d=scale.configure(a.secrets,a.slots)
        batch_sources(d)
        compile_all(d,a.languages)
    sys.path.insert(0,str(d))
    import fixture
    assert fixture.COUNT==a.secrets
    target=d/'batch'/('boundary' if a.boundary else 'input')
    exp,index,patterns=fixture.generate(target,a.mib,32 if a.boundary else 8,a.overlap)
    cores,threads,known=win_cpu.topology()
    assert known and win_cpu.symmetric_smt2()
    pool=cores if a.hyperthreading=='off' else threads
    limit=min(a.core_limit or len(pool),len(pool))
    counts=a.workers or ([limit] if a.hyperthreading and a.core_limit else sorted(set([limit,1,2,4,8,16,32])))
    configs=[]
    for n in counts:
        if not 1<=n<=limit:continue
        configs.append((pool[:n],['cores','threads'] if n<=len(cores) else ['threads']))
        if a.paired_smt and a.hyperthreading!='off' and n%2==0 and n<len(threads):
            configs.append(([x for g in win_cpu.topology.groups[:n//2] for x in g],['paired']))
    assert configs
    result={'slots':a.slots or 1<<(2*a.secrets-1).bit_length(),'expected':exp,'data_sha256':hashlib.sha256((target/'data.bin').read_bytes()).hexdigest(),
            'warmup':a.warmup,'repeats':a.repeats,'results':[],'errors':{},'physical_first':cores,'logical_cpus':threads}
    print(exp,result['data_sha256'],flush=True)
    rng=random.Random(73456)
    for j,layout in enumerate(a.layouts):
        langs=a.languages[j%len(a.languages):]+a.languages[:j%len(a.languages)]
        for lang in langs:
            ac=layout in ('compact','dense')
            cmd=['dotnet','batch/cs/Bench.dll'] if lang=='csharp' else [str(d/'batch'/(lang+'.exe'))]
            cmd+=[str(target/'data.bin'),'-','1','0','1',layout]
            env=dict(os.environ,DOTNET_TieredCompilation='0',DOTNET_CLI_TELEMETRY_OPTOUT='1')
            if lang=='csharp' and layout=='dense' and a.secrets>=500000:
                env['DOTNET_GCHeapHardLimit']='300000000'
            print('building',lang,layout,flush=True)
            try:
                with subprocess.Popen(cmd,cwd=d,env=env,stdin=subprocess.PIPE,stdout=subprocess.PIPE) as proc:
                    proc.stdin.write(patterns if ac else index)
                    proc.stdin.flush()
                    header=proc.stdout.readline().split()
                    if len(header)!=3:raise RuntimeError(('index',header,proc.poll()))
                    key,build,size=header
                    print('built',float(build),int(size),flush=True)
                    todo=[(ids,m,a.warmup,a.repeats,0) for ids,m in configs]
                    if a.confirm:
                        for b in range(1,6):
                            order=[c for c in configs if len(c[0]) in (1,16,32) and c[1]!=['paired']]
                            rng.shuffle(order)
                            todo.extend((ids,m,2,5,b) for ids,m in order if len(ids)==32)
                    for ids,modes,warm,reps,block in todo:
                        pin(proc,ids)
                        proc.stdin.write(f'{len(ids)} {warm} {reps}\n'.encode())
                        proc.stdin.flush()
                        rows=[]
                        for i in range(warm+reps):
                            kind,sec,c,h,check=proc.stdout.readline().split()
                            if kind!=(b'warmup' if i<warm else b'sample') or [int(c),int(h),int(check)]!=[0 if ac else exp['candidates'],exp['hits'],exp['checksum']]:
                                raise RuntimeError((kind,sec,c,h,check))
                            rows.append(dict(seconds=float(sec),hits=int(h),candidates=int(c),checksum=int(check)))
                        med=a.mib/statistics.median(r['seconds'] for r in rows[warm:])
                        rec=dict(language=lang,layout=layout,workers=len(ids),cpus=ids,modes=modes,block=block,
                                 median_mib_s=med,index_bytes=int(size),build_seconds=float(build),peak_working_set=win_cpu.peak(proc),
                                 samples=rows[warm:],warmups=rows[:warm])
                        result['results'].append(rec)
                        print('BENCH',lang,layout,len(ids),modes,block,round(med,2),flush=True)
                        a.output.write_text(json.dumps(result,indent=2))
                    proc.stdin.close()
                    if proc.wait()!=0:raise RuntimeError(proc.returncode)
            except Exception as e:
                result['errors'][lang+'/'+layout]=str(e)
                print('ERROR',lang,layout,e,flush=True)
                a.output.write_text(json.dumps(result,indent=2))
    return int(bool(result['errors']))
if __name__=='__main__':sys.exit(main())
