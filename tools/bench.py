"""Run the original MSO-19 bench cases via ESP-Sigrok. No USB serial access."""

import argparse, csv, http.client, struct, sys, time, statistics
from pathlib import Path


def request(body=None):
    c = http.client.HTTPConnection("192.168.4.1", timeout=6)
    try:
        c.request(
            "GET" if body is None else "POST",
            "/frame" if body is None else "/settings",
            body,
            {"X-MSO-Control": "1", "X-MSO-Drive": "isolated"},
        )
        r = c.getresponse()
        data = r.read()
        if r.status != 200:
            raise RuntimeError(data[:200])
        if body is not None:
            return
        h = r.getheader("X-MSO").split(",")
        x = r.getheader("X-Inputs").split(",")
        if x[11] != args.serial:
            raise RuntimeError("Unexpected MSO serial")
        return h, x, data
    finally:
        c.close()


def command(
    rate=10,
    probe=10,
    mv=1500,
    source=0,
    fall=False,
    mode=0,
    word=1,
    mask=0xFFFFFFFE,
    family=5,
    auto=True,
    stim=None,
):
    body = struct.pack(
        "<BBhBBBhBBBhBIIBB",
        rate,
        probe,
        mv,
        fall,
        auto,
        source,
        500,
        50,
        family,
        0,
        0,
        mode,
        word,
        mask,
        3 if stim else 0,
        2,
    )
    if stim:
        words, length, loops, enable, clock = stim
        body += struct.pack("<HBBB", length, loops, enable, clock) + bytes(
            words[i % len(words)] for i in range(1024)
        )
    return body


def arm(**kw):
    _, x, _ = request()
    request(command(**kw))
    return int(x[14]) + 1


def read(ticket):
    end = time.monotonic() + 8
    while time.monotonic() < end:
        h, x, data = request()
        if int(x[14]) != ticket:
            raise RuntimeError("Another controller changed settings")
        if len(data) == 3072 and x[12] == "0":
            rows = [
                (
                    (512 - ((a & 63) | ((b & 15) << 6))) * float(h[7]) - float(x[10]),
                    ((b >> 4) & 3) | ((d & 63) << 2),
                )
                for a, b, d in struct.iter_unpack("BBB", data)
            ]
            return rows, h[0] == "FORCED", float(h[7])
        if h[0] in ("USB ERROR", "NO TRIGGER", "LEVEL RANGE", "WAIT USB"):
            raise RuntimeError(h)
        time.sleep(0.045)
    raise TimeoutError("No record")


def save(folder, name, rows):
    with (folder / (name + ".csv")).open("x") as f:
        w = csv.writer(f)
        w.writerow(["sample", "volts", "logic_byte"])
        w.writerows((i, *row) for i, row in enumerate(rows))


def trigger(folder, log):
    import trigger_bench as ref
    from acquisition import SOURCES, pattern

    log.writerow(
        ["test", "pass", "forced", "expected_phase", "phase", "analog_matches", "mask"]
    )
    failed = []
    for c in ref.cases():
        s = c.inputs
        k = list(SOURCES).index(s.source)
        word, mask = 1, 0xFFFFFFFE
        if k >= 3:
            words, masks = pattern([s.logic, s.i2c, s.spi][k - 3], k >= 4)
            word = int.from_bytes(bytes(words), "big")
            mask = int.from_bytes(bytes(masks), "big")
        size = len(c.words)
        length = size if c.phase is not None else size * (1000 // size)
        loops = (3200 if c.phase is not None else 22000) // length + 1
        rows, forced, scale = read(
            arm(
                source=k,
                fall=not s.enter if k == 3 else c.falling,
                mode=s.mode,
                word=word,
                mask=mask,
                stim=(c.words, length, loops, c.mask, 10),
            )
        )
        ok, phase, matches = ref.check(c, rows, forced, scale)
        save(folder, c.name, rows)
        log.writerow([c.name, ok, forced, c.phase, phase, matches, c.mask])
        print(c.name, ok, flush=True)
        if not ok:
            failed.append(c.name)
            if c.name == "baseline":
                break
    if not failed:
        read(arm(stim=([255] * 100 + [0] * 924, 240, 12, 255, 138)))
        idle, forced, _ = read(arm(rate=13))
        save(folder, "idle", idle)
        if not forced or any(b or abs(v) > 0.5 for v, b in idle):
            failed.append("idle")
    if failed:
        raise RuntimeError(failed)


def sweep(folder, log):
    from d0_sweep import PLAN, analyze, mso_horiz_reg

    log.writerow(
        [
            "target_hz",
            "sec_div",
            "frame",
            "forced",
            "analog_hz",
            "digital_hz",
            "duty_pct",
            "min_samples",
            "max_samples",
            "clipped",
            "center_hz",
            "center_digital_hz",
            "center_duty_pct",
            "center_min_samples",
            "center_max_samples",
            "center_clipped",
        ]
    )
    for target, clock, n, divs in PLAN:
        length = 1000 if target == 5000000 else max(1, 200 // n) * n
        for div in divs:
            loops = max(2, int(target * div * 12 * n / length) + 2)
            for i in range(3):
                rows, forced, scale = read(
                    arm(
                        rate=list(mso_horiz_reg).index(div),
                        stim=(
                            [0] * (n // 2) + [1] * (n // 2),
                            length,
                            loops,
                            1,
                            {100000: 10, 1000000: 7, 10000000: 4}[clock],
                        ),
                    )
                )
                save(folder, f"{target}-{div}-{i}", rows)
                result = analyze(rows, div, scale)
                log.writerow(
                    [
                        target,
                        div,
                        i,
                        forced,
                        *result,
                        *analyze(rows[64:-64], div, scale),
                    ]
                )
                if target == 1000 and i == 0 and (forced or not result[0]):
                    raise RuntimeError("Check the D0 connection")


def pwm(code):
    if not 0 <= code <= 3072:
        raise ValueError(code)
    code = code or 3074
    request(struct.pack("<H", code))
    time.sleep(0.11)
    if int(request()[1][13]) != code:
        raise RuntimeError("Fixture code changed")


def thresholds(folder, log):
    from acquisition import FAMILIES

    log.writerow(
        [
            "family",
            "direction",
            "pass",
            "max_low",
            "min_high",
            "mean_low_V",
            "mean_high_V",
            "edge_sample",
            "edge_V",
            "transitions",
        ]
    )
    for family, name in enumerate(FAMILIES):
        # Configure family before approaching the candidate from either side.
        read(arm(rate=7, probe=1, mv=0, family=family))
        for up in (True, False):
            start, end = (0, 2300) if up else (2300, 0)
            for trial in range(2):
                tag = f"family{family}-{'up' if up else 'down'}-{trial}"

                def sample(code):
                    pwm(start)
                    pwm(code)
                    rows, _, scale = read(arm(rate=7, probe=1, mv=0, family=family))
                    save(folder, f"{tag}-{code}", rows)
                    if any(abs(v) >= 511 * scale for v, _ in rows):
                        raise RuntimeError("Clipped input")
                    return sum(b & 1 for _, b in rows) >= 512, statistics.mean(
                        v for v, _ in rows
                    )

                lo, hi = 0, 2300
                l, lv = sample(lo)
                h, hv = sample(hi)
                if l or not h:
                    raise RuntimeError(f"{name} D0 transition not bracketed")
                while hi - lo > 1:
                    mid = (lo + hi) // 2
                    high, v = sample(mid)
                    if high:
                        hi, hv = mid, v
                    else:
                        lo, lv = mid, v
                pwm(start)
                ticket = arm(
                    probe=1, mv=0, source=3, fall=not up, family=family, auto=False
                )
                time.sleep(0.72)
                pwm(end)
                rows, forced, _ = read(ticket)
                save(folder, tag + "-edge", rows)
                transitions = [
                    i for i in range(1, 1024) if (rows[i][1] ^ rows[i - 1][1]) & 1
                ]
                if not transitions or forced:
                    raise RuntimeError("Missing D0 edge")
                j = transitions[0]
                log.writerow(
                    [
                        name,
                        "up" if up else "down",
                        trial,
                        lo,
                        hi,
                        lv,
                        hv,
                        j,
                        (rows[j][0] + rows[j - 1][0]) / 2,
                        len(transitions),
                    ]
                )
                print(tag, lo, hi, flush=True)


if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("test", choices=["trigger", "sweep", "thresholds"])
    p.add_argument("directory", type=Path)
    p.add_argument(
        "--reference", type=Path, default=Path(__file__).resolve().parents[2] / "mso-19"
    )
    p.add_argument("--wiring", choices=["isolated-d0-10x", "rc-d0-1x"], required=True)
    p.add_argument("--serial", required=True, help="Expected MSO serial from the display")
    args = p.parse_args()
    if (args.test == "thresholds") != (args.wiring == "rc-d0-1x"):
        p.error("Wrong wiring for selected test")
    sys.path.insert(0, str(args.reference.resolve()))
    h, x, _ = request()
    if x[13] != "0" or x[15] != "0":
        p.error("Stop all outputs first")
    args.directory.mkdir()
    try:
        with (args.directory / "summary.csv").open("x", buffering=1) as f:
            {"trigger": trigger, "sweep": sweep, "thresholds": thresholds}[args.test](
                args.directory, csv.writer(f)
            )
    finally:
        request(bytes([0]))
