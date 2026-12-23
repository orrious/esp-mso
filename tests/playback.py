"""Compare browser -> C++ USB upload/GO/stop with native Phosphor."""
from pathlib import Path
import sys, subprocess, tempfile

root = Path(__file__).resolve().parents[1]
native = Path(sys.argv[1]).resolve() if len(sys.argv)>1 else root.parent / "mso-19"
sys.path.insert(0,str(native))
from patterns import Pattern
from pattern_driver import frames, OFF
from mso19 import packet

cases = [Pattern.loads(f.read_text()) for f in (native/'patterns').glob('*.mso-pattern.json')]
assert len(cases)>=5
cases += [Pattern(100000, 2, [255]*1000, 'burst', 127), Pattern(1000000, 5, [11,44,81], 'continuous')]
script = """const P=require('./main/generator.js');
const p=P.parse(require('fs').readFileSync(0,'utf8'));
process.stdout.write(P.packet(p));"""
stream=b"".join(subprocess.check_output(['node','-e',script],cwd=root,input=p.dumps().encode()) for p in cases)
with tempfile.TemporaryDirectory() as tmp:
    exe=Path(tmp)/'playback'
    subprocess.run(['g++','-std=c++20','-Imain','main/scope.cpp','tests/playback.cpp','-o',exe],cwd=root,check=True)
    rows=subprocess.check_output([exe],input=stream).splitlines()
    assert len(rows)==len(cases)
    for row,p in zip(rows,cases):
        actual=[bytes.fromhex(x.decode()) for x in row.split()]
        upload,go=frames(p)
        i=actual.index(packet(*upload))
        assert actual[i-1]==actual[-1]==packet(*OFF)
        assert actual[i+1]==packet(*go)
        assert actual.count(packet(*go))==1
print(len(cases),'Phosphor playback comparisons passed')
