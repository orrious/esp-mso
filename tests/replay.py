"""Exercise the Wi-Fi test planner without connecting or driving any hardware."""

from pathlib import Path
import sys, csv, struct, io, tempfile

root = Path(__file__).resolve().parents[1]
ref = Path(sys.argv[1]) if len(sys.argv) > 1 else root.parent / "mso-19"
sys.path[:0] = [str(root / "tools"), str(ref)]
import bench, trigger_bench

records = ref / "bench/trigger-check/final"
cases = list(trigger_bench.cases())


def fake_arm(**kw):
    b = bench.command(**kw)
    assert len(b) == (1054 if "stim" in kw else 25)
    assert b[24] == 2 and b[23] == (3 if "stim" in kw else 0)
    if "stim" in kw:
        length, loops, mask, clock = struct.unpack_from("<HBBB", b, 25)
        assert (
            2 <= length <= 1000
            and 0 < loops <= 127
            and mask
            and clock in (10, 138, 4, 7)
        )
    return b


def replay(b):
    if not cases:
        return [(0, 0)] * 1024, True, 0.043025
    c = cases.pop(0)
    assert b[28] == c.mask and list(b[30 : 30 + len(c.words)]) == c.words
    with (records / (c.name + ".csv")).open() as f:
        rows = [
            (float(r["volts_10x"]), int(r["logic_byte"])) for r in csv.DictReader(f)
        ]
    return rows, c.phase is None, 0.043025


bench.arm = fake_arm
bench.read = replay
with tempfile.TemporaryDirectory() as directory:
    result = io.StringIO()
    bench.trigger(Path(directory), csv.writer(result))
    assert not cases and len(result.getvalue().splitlines()) == 56
print("55 recorded cases passed")
