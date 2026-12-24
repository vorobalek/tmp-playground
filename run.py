#!/usr/bin/env python3
"""Compare scan kernels using one common fixture and controlled CPU affinity."""
import argparse, json, os, platform, shutil, statistics, subprocess, sys
from pathlib import Path
from fixture import generate
ROOT=Path(__file__).resolve().parent
OUT=ROOT/'build'
DATA=OUT/'fixture'

def run(cmd, **kw):
    print('+', ' '.join(map(str,cmd)),flush=True)
    return subprocess.run(list(map(str,cmd)),check=True,**kw)

def ver(cmd):
    return subprocess.check_output(cmd,text=True,stderr=subprocess.STDOUT).splitlines()[0]

def topology():
    if os.name=='nt':
        import win_cpu
        return win_cpu.topology()
    cpus=sorted(os.sched_getaffinity(0)) if hasattr(os,'sched_getaffinity') else list(range(os.cpu_count() or 1))
    groups={}
    known=True
    for cpu in cpus:
        d=Path(f'/sys/devices/system/cpu/cpu{cpu}/topology')
        try: key=(int((d/'physical_package_id').read_text()),int((d/'core_id').read_text()))
        except (OSError,ValueError): key=('unknown',cpu);known=False
        groups.setdefault(key,[]).append(cpu)
    first=[g[0] for g in groups.values()]
    siblings=[cpu for g in groups.values() for cpu in g[1:]]
    return first,first+siblings,known

def main():
    p=argparse.ArgumentParser()
    p.add_argument('--mib', type=int,default=128)
    p.add_argument('--repeats', type=int,default=3)
    p.add_argument('--warmup', type=int,default=1)
    p.add_argument('--languages',nargs='+',choices=['cpp','rust','csharp'],default=['cpp','rust','csharp'])
    p.add_argument('--layouts',nargs='+',choices=['flat','packed','compact','dense'],default=['flat','packed','compact','dense'])
    p.add_argument('--hyperthreading',choices=['on','off'],default=None,help='on: logical CPUs, off: one visible logical CPU per physical core; omit to compare both')
    p.add_argument('--core-limit',type=int,default=None,help='max logical CPUs with hyperthreading on; max distinct visible cores with off')
    p.add_argument('--workers',nargs='+',type=int,default=None,help='exact worker counts to test; default powers of two, visible physical core count and max')
    p.add_argument('--output',type=Path,default=ROOT/'results.json')
    p.add_argument('--dotnet-tfm',default=None)
    p.add_argument('--no-pin',action='store_true',help='disable CPU affinity; core-vs-SMT comparison then cannot be guaranteed')
    p.add_argument('--paired-smt',action='store_true',help='also benchmark both siblings per core on symmetric Windows SMT2')
    a=p.parse_args()
    if a.mib<1 or a.repeats<1 or a.warmup<0 or a.core_limit is not None and a.core_limit<1 or a.workers and min(a.workers)<1:p.error('Invalid benchmark dimensions')
    OUT.mkdir(exist_ok=True);a.output.parent.mkdir(parents=True,exist_ok=True)
    expected,index,patterns=generate(DATA,a.mib)
    print('Expected:',expected,flush=True)
    env=dict(os.environ,DOTNET_TieredCompilation='0',DOTNET_CLI_TELEMETRY_OPTOUT='1')
    cores,threads,known=topology()
    can_pin=not a.no_pin and shutil.which('taskset') and subprocess.run(['taskset','-c',str(threads[0]),'true'],stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL).returncode==0
    if os.name=='nt':
        import win_cpu
        can_pin=not a.no_pin
    if not known:print('WARNING: visible core topology unavailable; physical vs logical results cannot be distinguished reliably.')
    if not can_pin:print('WARNING: CPU affinity unavailable or disabled; worker counts are limits, not pinned topology.')
    print('Visible cores:',cores,'logical CPUs, physical-first:',threads,flush=True)
    modes=['cores','threads'] if a.hyperthreading is None else ['threads' if a.hyperthreading=='on' else 'cores']
    # Same CPU set/config is measured once and labeled with each applicable mode.
    configs={}
    for mode in modes:
        pool=cores if mode=='cores' else threads
        top=min(len(pool),a.core_limit or len(pool))
        counts=a.workers or ([top] if a.core_limit is not None and a.hyperthreading is not None else sorted({top,min(top,len(cores)),*(2**i for i in range(top.bit_length()) if 2**i<=top)}))
        for n in sorted(set(counts)):
            if n>top:continue
            cpus=tuple(pool[:n])
            configs.setdefault(cpus,[]).append(mode)
    if a.paired_smt:
        if os.name!='nt' or not can_pin or 'threads' not in modes or not win_cpu.symmetric_smt2():
            p.error('Paired SMT requires pinned Windows SMT2 with logical CPUs enabled')
        pairs=[cpu for pair in zip(cores,threads[len(cores):]) for cpu in pair]
        for n in sorted({len(c) for c in configs if len(c)%2==0 and len(c)<len(threads)}):
            configs[tuple(pairs[:n])]=['paired']
    if not configs:p.error('No requested worker counts available')
    info={'platform':platform.platform(),'machine':platform.machine(),'affinity':bool(can_pin),
          'visible_core_topology_known':known,'physical_first':cores,'logical_cpus':threads,
          'expected':expected,'repeats':a.repeats,'warmup':a.warmup,'results':[],'errors':{}}
    try:info['cpu']=next(line.split(':',1)[1].strip() for line in Path('/proc/cpuinfo').read_text().splitlines() if line.startswith('model name'))
    except (OSError,StopIteration):info['cpu']=platform.processor()
    commands={}
    for lang in a.languages:
        try:
            if lang=='cpp':
                info['cpp_version']=ver(['g++','--version'])
                run(['g++','-O3','-march=native','-DNDEBUG','-std=c++20','-pthread',ROOT/'engine.cpp','-lcrypto','-o',OUT/('cpp.exe' if os.name=='nt' else 'cpp')])
                cmd=[OUT/('cpp.exe' if os.name=='nt' else 'cpp')]
            elif lang=='rust':
                info['rust_version']=ver(['rustc','--version'])
                run(['rustc','--edition=2021','-C','opt-level=3','-C','target-cpu=native','-C','overflow-checks=off',ROOT/'engine.rs','-o',OUT/('rust.exe' if os.name=='nt' else 'rust')])
                cmd=[OUT/('rust.exe' if os.name=='nt' else 'rust')]
            else:
                sdk=ver(['dotnet','--version']);info['dotnet_version']=sdk
                major=int(sdk.split('.')[0]);tfm=a.dotnet_tfm or f'net{major}.0'
                if major<8:raise RuntimeError('Requires .NET 8 or newer')
                run(['dotnet','build',ROOT/'csharp/Bench.csproj','-c','Release',f'-p:TargetFramework={tfm}','-o',OUT/'cs'],env=env)
                cmd=['dotnet',OUT/'cs/Bench.dll']
            commands[lang]=cmd
        except (OSError,subprocess.CalledProcessError,RuntimeError,ValueError) as e:
            info['errors'][lang]=str(e);print(f'{lang}: {e}',file=sys.stderr,flush=True)
    rotation=0
    for layout in a.layouts:
        for cpus,mode_labels in sorted(configs.items(),key=lambda t:len(t[0])):
            workers=len(cpus)
            pin=['taskset','-c',','.join(map(str,cpus))] if can_pin and os.name!='nt' else []
            langs=list(commands)
            if langs:langs=langs[rotation%len(langs):]+langs[:rotation%len(langs)]
            rotation+=1
            for lang in langs:
                try:
                    cmd=pin+commands[lang]+[DATA/'data.bin','-',a.repeats,a.warmup,workers,layout]
                    # Windows children inherit the calling process affinity.
                    previous=win_cpu.current_mask() if can_pin and os.name=='nt' else None
                    try:
                        if previous:win_cpu.set_mask(sum(1<<i for i in cpus))
                        ac=layout in ('compact','dense')
                        with subprocess.Popen(list(map(str,cmd)),env=env,stdin=subprocess.PIPE,stdout=subprocess.PIPE) as proc:
                            output,_=proc.communicate(patterns if ac else index)
                            if proc.returncode:raise RuntimeError(f'exit {proc.returncode}')
                            peak=win_cpu.peak(proc) if os.name=='nt' else None
                    finally:
                        if previous:win_cpu.set_mask(previous)
                    proc.stdout=output.decode('ascii')
                    print(proc.stdout,flush=True)
                    samples=[];warmups=[]
                    meta,*lines=proc.stdout.strip().splitlines()
                    tag,build,size=meta.split()
                    if tag!='index':raise RuntimeError(meta)
                    for line in lines:
                        kind,secs,candidates,hits,checksum=line.split()
                        row={'seconds':float(secs),'candidates':int(candidates),'hits':int(hits),'checksum':int(checksum)}
                        if row['hits']!=expected['hits'] or row['checksum']!=expected['checksum'] or row['candidates']!=(0 if ac else expected['candidates']):raise RuntimeError(f'Incorrect result: {line}')
                        (samples if kind=='sample' else warmups).append(row)
                    assert len(samples)==a.repeats and len(warmups)==a.warmup
                    med=statistics.median(s['seconds'] for s in samples)
                    rec={'language':lang,'layout':layout,'workers':workers,'cpus':cpus,'modes':mode_labels,
                        'index_bytes':int(size),'build_seconds':float(build),'peak_working_set':peak,
                        'median_seconds':med,'median_mib_s':a.mib/med,
                        'min_mib_s':a.mib/max(s['seconds'] for s in samples),
                        'max_mib_s':a.mib/min(s['seconds'] for s in samples),'samples':samples,'warmups':warmups}
                    info['results'].append(rec)
                    print(f'BENCH {lang} {layout} workers={workers} {mode_labels} median_mib_s={rec["median_mib_s"]:.2f} min={rec["min_mib_s"]:.2f} max={rec["max_mib_s"]:.2f}',flush=True)
                except (OSError,subprocess.CalledProcessError,RuntimeError,AssertionError,ValueError) as e:
                    info['errors'][f'{lang}/{layout}/{workers}']=str(e);print(f'{lang}: {e}',file=sys.stderr,flush=True)
                a.output.write_text(json.dumps(info,indent=2)+'\n')
    a.output.write_text(json.dumps(info,indent=2)+'\n')
    print('\nMedian throughput (MiB/s):')
    for v in info['results']:print(f'{v["language"]:8s} {v["layout"]:7s} {v["workers"]:2d} {v["median_mib_s"]:10.2f}')
    return int(bool(info['errors']))
if __name__=='__main__':sys.exit(main())
