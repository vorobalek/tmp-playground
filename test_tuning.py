"""Native calibration, explicit override and registry interoperability tests."""
import argparse
import json
import subprocess
import tempfile
from pathlib import Path
from random import Random

from fixture import reference, registry
from run import EXE, BUILD, get_plan, execute


def check(exe):
    patterns = [Random(i).randbytes(32) for i in range(64)]
    data = b'prefix' + b'X'.join(patterns) + patterns[5] + b'suffix'
    expected = reference(patterns, data)
    dimensions = ['--secret-count',str(len(patterns)), '--min-secret-bytes','32',
                  '--core-limit','1','--tune-mib','1','--tune-repeats','1','--tune-min-ms','1']
    with tempfile.TemporaryDirectory() as root:
        path = Path(root)/'data.bin'
        path.write_bytes(data)

        for locked in (False, True):
            manual = ['--anchor-bytes','13','--wm-block-bytes','5','--wm-shift-bits','4',
                      '--wm-slots','256','--slots','128','--index-layout','packed',
                      '--wm-probes','2','--cursors-per-thread','3'] if locked else []
            cmd = [str(exe),'--calibrate',*dimensions,'--tune-trials','20','--no-tune-cache',*manual]
            result = json.loads(subprocess.check_output(cmd,text=True))
            assert result['reference_hits'] >= 1 and result['distinct_index_trials'] <= 20
            assert result['strategy']=='successive-halving-v2' and not result['cache_hit']
            assert any(t['stage']=='holdout-final' for t in result['trials'])
            assert all(t['passes']>=1 for t in result['trials'])
            assert result['baseline_mib_s'] > 0 and result['selected_mib_s'] > 0
            plan = get_plan(exe,result['args'])
            for field in ('count','workers','anchor_bytes','wm_block_bytes','wm_shift_bits',
                          'wm_slots','slots','index_layout','wm_probes','cursors_per_thread'):
                assert plan[field] == result['plan'][field], (field,plan,result['plan'])
            if locked:
                assert (plan['anchor_bytes'],plan['wm_block_bytes'],plan['wm_shift_bits'],
                        plan['wm_slots'],plan['slots'],plan['index_layout'],plan['wm_probes'],
                        plan['cursors_per_thread']) == (13,5,4,256,128,'packed',2,3)
            _,_,_,samples,_=execute(exe,result['args']+['--input',str(path)],registry(patterns,plan))
            assert all(samples[0][k]==expected[k] for k in expected)

        cache=Path(root)/'profiles'
        cmd=[str(exe),'--calibrate',*dimensions,'--tune-trials','2','--tune-cache',str(cache),
             '--secret-length-histogram','32:32,40:32']
        first=json.loads(subprocess.check_output(cmd,text=True))
        second=json.loads(subprocess.check_output(cmd,text=True))
        assert first['cache_saved'] and not first['cache_hit'] and second['cache_hit'] and first['args']==second['args']
        assert len(list(cache.glob('*.profile')))==1
        changed=json.loads(subprocess.check_output(cmd[:-1]+['32:64'],text=True))
        assert not changed['cache_hit'] and changed['cache_saved']
        for file in cache.glob('*.profile'):file.write_text('broken')
        repaired=json.loads(subprocess.check_output(cmd,text=True))
        assert not repaired['cache_hit']
        # Default is physical where the topology can be determined.
        default=get_plan(exe,['--secret-count','64'])
        if default['topology_known']:
            assert default['hyperthreading']=='off'
        auto=['--algorithm','wm','--index-layout','bitmap','--wm-shift-bits','2',
              '--cursors-per-thread','auto',*dimensions]
        plan=get_plan(exe,auto)
        assert plan['cursor_auto'] and plan['cursors_per_thread']==1
        selected,_,_,samples,_=execute(exe,auto+['--input',str(path)],registry(patterns,plan))
        assert selected['cursor_auto'] and selected['cursors_per_thread'] in (1,2,4,8,16,32)
        assert all(samples[0][k]==expected[k] for k in expected)
        path.write_bytes(b'')
        selected,_,_,samples,_=execute(exe,auto+['--input',str(path)],registry(patterns,plan))
        assert selected['cursors_per_thread']==1 and samples[0]['hits']==0

    for invalid in (['--calibrate','--secret-count','5'],
                    ['--algorithm','rk','--secret-count','5','--cursors-per-thread','auto','--plan'],
                    ['--calibrate','--secret-count','5','--min-secret-bytes','32','--secret-length-histogram','32:6'],
                    ['--calibrate','--secret-count','5','--min-secret-bytes','32','--tune-trials','0']):
        assert subprocess.run([str(exe),*invalid],stdout=subprocess.PIPE,stderr=subprocess.PIPE).returncode!=0
    print('AUTOTUNE CORRECTNESS passed: native synthetic plan, all manual overrides, external registry round trip, actual-input auto cursors, empty input and invalid options',flush=True)


if __name__=='__main__':
    parser=argparse.ArgumentParser()
    parser.add_argument('--sanitized',action='store_true')
    a=parser.parse_args()
    check(BUILD/('scanner-sanitized.exe' if EXE.suffix=='.exe' else 'scanner-sanitized') if a.sanitized else EXE)
