"""Replay fixed, pretokenized requests through the real engine's --serve pipe."""
import argparse
import json
import subprocess
import threading
import time
from pathlib import Path


def run(exe, config, cases, output, deterministic, smoke):
    args = json.loads(config.read_text(encoding="utf-8"))["args"]
    command = [str(exe.resolve()), "--serve", *args]
    if deterministic:
        command.append("--deterministic")
    results = []
    start = time.perf_counter()
    with output.with_suffix(".log").open("w", encoding="utf-8") as log:
        proc = subprocess.Popen(command, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                stderr=log, text=True, encoding="utf-8")
        timeout = threading.Timer(600, proc.kill)
        timeout.start()
        try:
            def receive():
                line = proc.stdout.readline()
                if not line or line.startswith("ERR"):
                    raise RuntimeError(line or f"engine closed the pipe, see {log.name}")
                return line.strip().split()

            while receive()[0] != "READY":
                pass
            ready = time.perf_counter() - start
            print(f"READY after {ready:.2f}s", flush=True)
            jobs = [(case, False) for case in cases]
            if smoke:
                jobs += [(cases[1], True), (cases[0], False)]
            for case, cancel in jobs:
                ids = case["ids"]
                limit = case["max_tokens"]
                tokens = []
                first_ms = None
                t0 = time.perf_counter()
                print(f"GEN {limit} temperature=0 " + ",".join(map(str, ids)),
                      file=proc.stdin, flush=True)
                while True:
                    row = receive()
                    if row[0] == "T":
                        if not tokens:
                            first_ms = round(1000 * (time.perf_counter() - t0), 2)
                        tokens.append(int(row[1]))
                        if cancel and len(tokens) == 8:
                            print("STOP", file=proc.stdin, flush=True)
                    elif row[0] == "DONE":
                        break
                if len(tokens) != int(row[1]) or int(row[2]) != len(ids):
                    raise RuntimeError(f"wrong counts {len(tokens)} {row}")
                if not tokens or len(tokens) > limit or row[5] not in (
                        ("cancel",) if cancel else ("length", "stop")):
                    raise RuntimeError(f"bad completion {row}")
                result = dict(tokens=tokens, done=row[1:], first_ms=first_ms)
                results.append(result)
                print(len(tokens), row[3:9], flush=True)
            proc.stdin.close()
            if proc.wait(timeout=30):
                raise RuntimeError(f"engine exit {proc.returncode}")
        finally:
            timeout.cancel()
            if proc.poll() is None:
                proc.kill()
                proc.wait()
            proc.stdin.close()
            proc.stdout.close()
    output.write_text(json.dumps(dict(command=command, ready_s=ready, results=results)),
                      encoding="utf-8")
    return results


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("exe", type=Path)
    parser.add_argument("config", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--deterministic", action="store_true")
    parser.add_argument("--smoke", action="store_true", help="also cancel and retry")
    parser.add_argument("--compare", type=Path, help="previous result to compare token by token")
    opt = parser.parse_args()
    fixture = Path(__file__).with_name("qwen38_cases.json")
    data = json.loads(fixture.read_text(encoding="utf-8"))
    rows = run(opt.exe, opt.config, data, opt.output, opt.deterministic, opt.smoke)
    if opt.compare:
        reference = json.loads(opt.compare.read_text(encoding="utf-8"))["results"]
        if len(rows) != len(reference):
            raise SystemExit("request count mismatch")
        for index, (before, after) in enumerate(zip(reference, rows)):
            if opt.smoke and index == len(data):  # STOP delivery is asynchronous
                continue
            a, b = before["tokens"], after["tokens"]
            if a != b:
                pos = next((i for i, pair in enumerate(zip(a, b)) if pair[0] != pair[1]),
                           min(len(a), len(b)))
                raise SystemExit(f"request {index}, first difference at token {pos}")
            if before["done"][4] != after["done"][4]:
                raise SystemExit(f"request {index}, finish reason mismatch")
        print("token IDs and finish reasons match")
