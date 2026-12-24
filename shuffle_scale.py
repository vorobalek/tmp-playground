import sys,subprocess,shutil
from pathlib import Path
from scale import configure
out=Path(sys.argv[1]).resolve()
for n,slots in [(10000,131072),(100000,524288),(1000000,4194304)]:
    d=configure(n,slots)
    subprocess.run([sys.executable,'run.py','--mib','1','--layouts','packed','--workers','32','--repeats','1'],cwd=d,check=True)
    s=(d/'recheck.py').read_text()
    layouts=['packed','compact'] if n==1000000 else ['packed','compact','dense']
    (d/'shuffle.py').write_text(s.replace("['flat','packed','compact','dense']",repr(layouts)))
    subprocess.run([sys.executable,'shuffle.py'],cwd=d,check=True)
    shutil.copyfile(d/'build/recheck.json',out/f'shuffle{n}.json')
