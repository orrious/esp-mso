"""Compare the exact USB packets with the sibling Linux instrument driver."""

from pathlib import Path
import subprocess, sys, tempfile
from unittest.mock import patch

root = Path(__file__).resolve().parents[1]
sys.path.insert(
    0, str(Path(sys.argv[1]) if len(sys.argv) > 1 else root.parent / "mso-19")
)
from acquisition import Inputs, FAMILIES, SOURCES, pattern
from trigger_bench import cases
from loopback import set_out, capture_d0
import mso19


class Port:
    def __init__(self):
        self.commands = []

    def write(self, b):
        self.commands.append(b)

    def read(self, n):
        return bytes([6]) * n

    def flush(self):
        pass


def case(rate, opts=Inputs(), fall=False, output=0, probe=10):
    scope = mso19.Scope.__new__(mso19.Scope)
    scope.serial_number = "4302534450012345678"
    scope.zero, scope.step, scope.settings, scope.port = 344, 0.0043025, None, Port()
    source = list(SOURCES).index(opts.source)
    if source == 3:
        fall = not opts.enter
    word, mask = 1, 0xFFFFFFFE
    if source >= 3:
        w, m = pattern([opts.logic, opts.i2c, opts.spi][source - 3], source >= 4)
        word = int.from_bytes(bytes(w), "big")
        mask = int.from_bytes(bytes(m), "big")
    with patch("time.sleep"):
        if output == 1:
            set_out(scope, 1000)
            scope.capture(list(mso19.mso_horiz_reg)[rate], probe, 1.5, fall, inputs=opts)
            set_out(scope, 0)
        elif output == 2:
            capture_d0(scope, live=True)
        else:
            scope.capture(
                list(mso19.mso_horiz_reg)[rate], probe, 1.5, fall, inputs=opts
            )
    args = [
        rate,
        probe,
        1500,
        int(fall),
        source,
        opts.position,
        opts.width,
        list(FAMILIES).index(opts.family),
        int(opts.ac),
        round(opts.offset * 1000),
        opts.mode,
        word,
        mask,
        output,
    ]
    return " ".join(map(str, args)), scope.port.commands


def unpack(packets):
    pairs = []
    for packet in packets:
        assert packet[:5] == b"@LDS~" and packet[-1:] == b"~"
        pairs.extend(zip(packet[5:-1:2], packet[6:-1:2]))
    return pairs


tests = [case(i) for i in range(20)]
tests.extend(case(10, t.inputs, t.falling) for t in cases())
tests.extend(
    case(9, Inputs(position=-40, offset=-0.2, ac=True, family=fam), True, probe=1)
    for fam in FAMILIES
)
tests.extend(case(9, output=o) for o in [1, 2])
with tempfile.TemporaryDirectory() as temp:
    exe = Path(temp) / "parity"
    subprocess.run(
        [
            "g++",
            "-std=c++20",
            "-Imain",
            "main/scope.cpp",
            "tests/parity.cpp",
            "-o",
            exe,
        ],
        cwd=root,
        check=True,
    )
    lines = subprocess.check_output(
        [exe], input="\n".join(a for a, b in tests), text=True
    ).splitlines()
    assert len(lines) == len(tests)
    for line, (args, expected) in zip(lines, tests):
        actual = [bytes.fromhex(x) for x in line.split()]
        if args.endswith((" 0", " 1")):
            assert unpack(actual) == unpack(expected), args
        else:
            assert max(actual, key=len) == max(expected, key=len)
            # Setup order differs. Compare burst, routing, arming, data read and cleanup.
            start = next(i for i, p in enumerate(actual) if len(p) > 4000)
            ref = next(i for i, p in enumerate(expected) if len(p) > 4000)
            assert actual[start + 1] == expected[ref + 1]
            assert unpack(actual[start + 2 :]) == unpack(expected[ref + 6 :]), args
print(len(tests), "USB packet comparisons passed")
