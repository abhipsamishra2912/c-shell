import re, sys
from collections import defaultdict

pat = re.compile(r"SCHED pid=(\d+) event=(\w+) tick=(\d+)(?: cpu_ticks=(\d+))?")

def parse(path):
    data = defaultdict(dict)
    for line in open(path):
        m = pat.search(line)
        if not m:
            continue
        pid, event, tick, cpu = m.groups()
        pid, tick = int(pid), int(tick)
        data[pid][event] = tick
        if cpu is not None:
            data[pid]["cpu_ticks"] = int(cpu)
    return data

def summarize(path, label):
    data = parse(path)
    turnaround, waiting, response = [], [], []
    for pid, d in data.items():
        if not all(k in d for k in ("arrival", "start", "complete", "cpu_ticks")):
            continue
        ta = d["complete"] - d["arrival"]
        rt = d["start"] - d["arrival"]
        wt = ta - d["cpu_ticks"]  # approx: turnaround minus CPU time actually used
        turnaround.append(ta); waiting.append(wt); response.append(rt)
    n = len(turnaround) or 1
    print(f"{label}: avg turnaround={sum(turnaround)/n:.1f}  "
          f"avg waiting={sum(waiting)/n:.1f}  avg response={sum(response)/n:.1f}  (n={n})")
    return sum(turnaround)/n, sum(waiting)/n, sum(response)/n

if __name__ == "__main__":
    for path, label in zip(sys.argv[1::2], sys.argv[2::2]):
        summarize(path, label)