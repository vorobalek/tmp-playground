#!/usr/bin/env python3
"""Evaluate native synthetic calibration on a separate Python-generated corpus."""
import argparse
from collections import Counter
import json
from pathlib import Path
import random
import statistics
import subprocess
import time

from fixture import generate, registry
from run import BUILD, EXE, compile_engine, get_plan, execute


def main():
    p=argparse.ArgumentParser()
    p.add_argument('--size',type=int,required=True)
    p.add_argument('--mib',type=int,default=128)
    p.add_argument('--tune-mib',type=int,default=128)
    p.add_argument('--tune-trials',type=int,default=24)
    p.add_argument('--tune-repeats',type=int,default=5)
    p.add_argument('--tune-min-ms',type=int,default=200)
    p.add_argument('--sample-min-ms',type=int,default=100)
    p.add_argument('--workers',type=int,default=4)
    p.add_argument('--skip-build',action='store_true')
    p.add_argument('--output',type=Path,default=Path('results.json'))
    a=p.parse_args()
    exe=EXE if a.skip_build else compile_engine()
    path=BUILD/'autotune-input.bin'
    patterns,expected=generate(path,a.size,a.mib)
    minlen=min(map(len,patterns))
    cpu=['--core-limit',str(a.workers),'--hyperthreading','off']
    dimensions=['--secret-count',str(a.size),'--min-secret-bytes',str(minlen),*cpu]
    hist=','.join(f'{n}:{c}' for n,c in sorted(Counter(map(len,patterns)).items()))
    budget=['--tune-mib',str(a.tune_mib),'--tune-trials',str(a.tune_trials),'--tune-repeats',str(a.tune_repeats),'--tune-min-ms',str(a.tune_min_ms),'--no-tune-cache','--secret-length-histogram',hist]
    start=time.perf_counter()
    calibration=json.loads(subprocess.check_output([str(exe),'--calibrate',*dimensions,*budget],text=True))
    elapsed=time.perf_counter()-start
    plan=calibration['plan']
    print(f"AUTO count={a.size} workers={plan['workers']} baseline_mib_s={calibration['baseline_mib_s']:.2f} selected_mib_s={calibration['selected_mib_s']:.2f} index_bytes={calibration['index_bytes']} trials={calibration['distinct_index_trials']} wall_seconds={elapsed:.3f} anchor={plan['anchor_bytes']} q={plan['wm_block_bytes']} bits={plan['wm_shift_bits']} probes={plan['wm_probes']} cursors={plan['cursors_per_thread']} wm_slots={plan['wm_slots']} slots={plan['slots']} layout={plan['index_layout']}",flush=True)
    prior=['--algorithm','wm','--index-layout','bitmap','--wm-block-bytes','4','--wm-shift-bits','2','--anchor-bytes','16',*dimensions]
    previous_cursors=8 if a.size<=10000 else 4 if a.size<=100000 else 16
    profiles={
        'baseline':prior+['--cursors-per-thread','1'],
        'prior-profile':prior+['--cursors-per-thread',str(previous_cursors)],
        'cursor-auto':prior+['--cursors-per-thread','auto','--tune-mib',str(a.tune_mib),'--tune-repeats',str(a.tune_repeats),'--tune-min-ms',str(a.tune_min_ms)],
        'full-auto':calibration['args'],
    }
    entries=list(profiles.items());random.Random(9950).shuffle(entries)
    result={'calibration':calibration,'calibration_wall_seconds':elapsed,'holdout':[],'fixture':expected}
    for name,args in entries:
        prospective=get_plan(exe,args)
        blob=registry(patterns,prospective)
        started=time.perf_counter()
        plan,build,size,rows,diag=execute(exe,args+['--input',str(path),'--warmup','1','--repeats','3','--sample-min-ms',str(a.sample_min_ms),'--diagnostics'],blob)
        wall=time.perf_counter()-started
        assert len(rows)==4 and all(r['hits']==expected['hits'] and r['checksum']==expected['checksum'] for r in rows),(name,rows)
        samples=[r['seconds'] for r in rows if r['kind']=='sample']
        speed=a.mib/statistics.median(samples)
        result['holdout'].append({'profile':name,'plan':plan,'index_bytes':size,'build_seconds':build,
                                  'wall_seconds':wall,'median_mib_s':speed,'samples':rows,'diagnostics':diag})
        print(f"HOLDOUT count={a.size} profile={name} workers={plan['workers']} cursors={plan['cursors_per_thread']} anchor={plan['anchor_bytes']} q={plan['wm_block_bytes']} bits={plan['wm_shift_bits']} probes={plan['wm_probes']} slots={plan['slots']} wm_slots={plan['wm_slots']} index_bytes={size} hot_bytes={plan['primary_hot_bytes']} median_mib_s={speed:.2f} min={a.mib/max(samples):.2f} max={a.mib/min(samples):.2f} wall_seconds={wall:.3f} hits={expected['hits']}",flush=True)
    a.output.parent.mkdir(exist_ok=True,parents=True)
    a.output.write_text(json.dumps(result,indent=2)+'\n')


if __name__=='__main__':main()
