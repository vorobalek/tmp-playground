#!/usr/bin/env python3
"""Benchmark orchestration only: CPU affinity, thread counts, and index selection live in C++."""
import argparse,json,os,platform,random,statistics,subprocess,sys,time
from pathlib import Path
from fixture import generate,registry
ROOT=Path(__file__).resolve().parent
BUILD=ROOT/'build'
EXE=BUILD/('scanner.exe' if os.name=='nt' else 'scanner')
def compile_engine(sanitize=False):
    BUILD.mkdir(exist_ok=True)
    exe=BUILD/('scanner-sanitized.exe' if os.name=='nt' else 'scanner-sanitized') if sanitize else EXE
    flags=['-O1','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer'] if sanitize else ['-O3','-march=native','-DNDEBUG']
    if sanitize and os.name!='nt':flags+=['-no-pie']
    subprocess.run(['g++','-std=c++20','-pthread','-I'+str(ROOT/'src'),*flags,*map(str,sorted((ROOT/'src').rglob('*.cpp'))),'-lcrypto','-o',str(exe)],check=True)
    return exe

def get_plan(exe,args):
    return json.loads(subprocess.check_output([str(exe),'--plan',*args],text=True))

def execute(exe,args,blob):
    p=subprocess.run([str(exe),*args],input=blob,stdout=subprocess.PIPE,check=True)
    lines=p.stdout.decode().splitlines()
    if not lines[0].startswith('plan ') or not lines[1].startswith('index '):raise RuntimeError('engine output')
    plan=json.loads(lines[0][5:]);_,build,size=lines[1].split()
    rows=[];diag={}
    for line in lines[2:]:
        if line.startswith('diagnostic '):
            _,steps,zero,positions=line.split()
            steps,zero,positions=map(int,(steps,zero,positions))
            diag.update(steps=steps,zero_steps=zero,positions=positions,
                        mean_shift=positions/steps if steps else None,
                        zero_fraction=zero/steps if steps else None)
            continue
        if line.startswith('peak_rss_kib '):
            diag['peak_rss_kib']=int(line.split()[1])
            continue
        kind,sec,cand,hits,checksum=line.split()

        rows.append({'kind':kind,'seconds':float(sec),'candidates':int(cand),'hits':int(hits),'checksum':int(checksum)})
    return plan,float(build),int(size),rows,diag

PROFILES={
'rk-auto':['--algorithm','rk'],
'rk-bitmap':['--algorithm','rk','--index-layout','bitmap'],
'rkf-bitmap':['--algorithm','rk-filter','--index-layout','bitmap'],
'wm-bitmap':['--algorithm','wm','--index-layout','bitmap'],
'rk-compact':['--algorithm','rk','--target-load','0.40'],
'rkf-auto':['--algorithm','rk-filter'],
'rkf-2':['--algorithm','rk-filter','--filter-probes','2'],
'rkf-4':['--algorithm','rk-filter','--filter-probes','4'],
'wm-auto':['--algorithm','wm'],
'wm-q4':['--algorithm','wm','--wm-block-bytes','4'],
 'wm-q6':['--algorithm','wm','--wm-block-bytes','6'],
'wm8':['--algorithm','wm','--index-layout','bitmap','--wm-block-bytes','4','--wm-shift-bits','8'],
'wm4':['--algorithm','wm','--index-layout','bitmap','--wm-block-bytes','4','--wm-shift-bits','4'],
'wm4-small':['--algorithm','wm','--index-layout','bitmap','--wm-block-bytes','4','--wm-shift-bits','4','--l3-budget-percent','32'],
'wm2':['--algorithm','wm','--index-layout','bitmap','--wm-block-bytes','4','--wm-shift-bits','2'],
'wm2-2':['--algorithm','wm','--index-layout','bitmap','--wm-block-bytes','4','--wm-shift-bits','2','--wm-probes','2'],
'wm-bloom':['--algorithm','wm','--index-layout','bitmap','--wm-block-bytes','4','--wm-shift-bits','1'],
'wm-bloom-2':['--algorithm','wm','--index-layout','bitmap','--wm-block-bytes','4','--wm-shift-bits','1','--wm-probes','2'],

'ac-compact':['--algorithm','ac','--ac-layout','compact'],
'ac-dense':['--algorithm','ac','--ac-layout','dense'],
}
def main():
    p=argparse.ArgumentParser()
    p.add_argument('--sizes',nargs='+',type=int,default=[10000])
    p.add_argument('--mib',type=int,default=128)
    p.add_argument('--repeats',type=int,default=3)
    p.add_argument('--warmup',type=int,default=1)
    p.add_argument('--workers',nargs='+',type=int)
    p.add_argument('--cursors',nargs='+',type=int,help='Sweep Wu–Manber cursors per worker; omit for native defaults')
    p.add_argument('--hyperthreading',choices=['on','off'])
    p.add_argument('--core-limit',type=int,default=0)
    p.add_argument('--profiles',nargs='+',choices=list(PROFILES),default=list(PROFILES))
    p.add_argument('--output',type=Path,default=ROOT/'results.json')
    p.add_argument('--skip-build',action='store_true')
    p.add_argument('--blocks',type=int,default=1)
    p.add_argument('--engine-args',nargs=argparse.REMAINDER,default=[])
    a=p.parse_args()
    if a.cursors and (min(a.cursors)<1 or max(a.cursors)>32):raise ValueError('cursor count must be 1..32')
    if a.cursors and '--cursors-per-thread' in a.engine_args:raise ValueError('choose either --cursors or --engine-args cursor override')
    if min(a.sizes)<10000 or a.mib<1 or a.repeats<1 or a.warmup<0 or a.blocks<1:raise ValueError('invalid dimensions')
    exe=EXE if a.skip_build else compile_engine()
    result={'platform':platform.platform(),'compiler':subprocess.check_output(['g++','--version'],text=True).splitlines()[0],'results':[],'errors':[],'fixtures':[]}
    rng=random.Random(9950)
    for count in a.sizes:
        data=BUILD/'data.bin';patterns,expected=generate(data,count,a.mib);result['fixtures'].append(expected)
        base=['--secret-count',str(count),'--min-secret-bytes',str(min(map(len,patterns)))]
        logical=get_plan(exe,base+['--hyperthreading','on'])
        core=None
        if logical['topology_known']:core=get_plan(exe,base+['--hyperthreading','off'])
        configs={}
        for mode in ([a.hyperthreading] if a.hyperthreading else ['off','on']):
            if mode=='off' and core is None:continue
            maxw=(logical if mode=='on' else core)['workers']
            limit=min(maxw,a.core_limit or maxw)
            counts=a.workers or ([limit] if a.core_limit and a.hyperthreading else sorted({1,limit,min(limit,core['workers'] if core else limit)}))
            for w in counts:
                if w<1 or w>limit:continue
                args=base+['--hyperthreading',mode,'--core-limit',str(w)]
                plan=get_plan(exe,args)
                configs.setdefault(tuple(plan['cpus']),args)
        if not configs:raise RuntimeError('no available CPU configurations')
        jobs=[];blobs={}
        for cpu_args in configs.values():
            for profile in a.profiles:
                counts=a.cursors if a.cursors and PROFILES[profile][1]=='wm' else [None]
                for cursors in counts:
                    args=cpu_args+PROFILES[profile]+a.engine_args
                    if cursors is not None:args+=['--cursors-per-thread',str(cursors)]
                    plan=get_plan(exe,args)
                    key=(plan['algorithm']=='ac',plan['anchor_bytes'],plan['base'],plan['wm_block_bytes'],plan['wm_slots'],plan['wm_shift_bits'],plan['wm_probes'])
                    if key not in blobs:blobs[key]=registry(patterns,plan)
                    jobs.append((profile,args,key))
        for b in range(a.blocks):
            rng.shuffle(jobs)
            for profile,args,key in jobs:
                try:
                    plan,build,size,rows,diag=execute(exe,args+['--input',str(data),'--repeats',str(a.repeats),'--warmup',str(a.warmup),'--diagnostics'],blobs[key])
                    if len(rows)!=a.repeats+a.warmup or any(r['hits']!=expected['hits'] or r['checksum']!=expected['checksum'] for r in rows):raise RuntimeError('correctness mismatch')
                    samples=[r['seconds'] for r in rows if r['kind']=='sample']
                    if len(samples)!=a.repeats:raise RuntimeError('invalid sample count')
                    throughput=a.mib/statistics.median(samples)
                    rec={'profile':profile,'block':b,'plan':plan,'build_seconds':build,'index_bytes':size,'median_mib_s':throughput,'samples':rows,'diagnostics':diag}
                    result['results'].append(rec)
                    print(f"BENCH count={count} profile={profile} workers={plan['workers']} cursors={plan['cursors_per_thread']} cpus={plan['cpus']} slots={plan['slots']} wm_slots={plan['wm_slots']} index_bytes={size} hot_bytes={plan['hot_bytes']} primary_hot_bytes={plan['primary_hot_bytes']} median_mib_s={throughput:.2f} min={a.mib/max(samples):.2f} max={a.mib/min(samples):.2f} build_ms={build*1000:.3f} hits={expected['hits']} wm_bits={plan['wm_shift_bits']} wm_probes={plan['wm_probes']} mean_shift={diag.get('mean_shift')} zero_fraction={diag.get('zero_fraction')} peak_rss_kib={diag.get('peak_rss_kib')}",flush=True)
                except Exception as e:
                    result['errors'].append({'profile':profile,'args':args,'error':str(e)});print('ERROR',profile,e,file=sys.stderr,flush=True)
                a.output.parent.mkdir(exist_ok=True,parents=True);a.output.write_text(json.dumps(result,indent=2)+'\n')
    return int(bool(result['errors']))
if __name__=='__main__':sys.exit(main())
