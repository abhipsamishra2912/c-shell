# bar_chart.py
# Usage: python3 bar_chart.py ../logs/fifo_run.log FIFO ../logs/rr_run.log RR ../logs/mlfq_run.log MLFQ
#
# Reuses the same parsing logic as compare_metrics.py, then renders a
# grouped bar chart (turnaround / waiting / response) across schedulers.

import re
import sys
from collections import defaultdict

import matplotlib.pyplot as plt
import numpy as np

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


def summarize(path):
    data = parse(path)
    turnaround, waiting, response = [], [], []
    for pid, d in data.items():
        if not all(k in d for k in ("arrival", "start", "complete", "cpu_ticks")):
            continue
        ta = d["complete"] - d["arrival"]
        rt = d["start"] - d["arrival"]
        wt = ta - d["cpu_ticks"]
        turnaround.append(ta)
        waiting.append(wt)
        response.append(rt)
    n = len(turnaround) or 1
    return sum(turnaround) / n, sum(waiting) / n, sum(response) / n, n


if __name__ == "__main__":
    labels = []
    turnarounds, waitings, responses = [], [], []

    for path, label in zip(sys.argv[1::2], sys.argv[2::2]):
        ta, wt, rt, n = summarize(path)
        labels.append(f"{label}\n(n={n})")
        turnarounds.append(ta)
        waitings.append(wt)
        responses.append(rt)
        print(f"{label}: turnaround={ta:.1f} waiting={wt:.1f} response={rt:.1f} (n={n})")

    x = np.arange(len(labels))
    width = 0.25

    fig, ax = plt.subplots(figsize=(8, 5))
    ax.bar(x - width, turnarounds, width, label="Avg Turnaround")
    ax.bar(x, waitings, width, label="Avg Waiting")
    ax.bar(x + width, responses, width, label="Avg Response")

    ax.set_ylabel("Ticks")
    ax.set_title("Scheduler comparison: turnaround / waiting / response")
    ax.set_xticks(x)
    ax.set_xticklabels(labels)
    ax.legend()

    # Value labels on top of each bar
    for bars in ax.containers:
        ax.bar_label(bars, fmt="%.1f", padding=2, fontsize=8)

    plt.gcf().text(
        0.99, 0.01,
        "Abhipsa Mishra \u2014 CS3.301 Mini-Project 1",
        ha="right", va="bottom", fontsize=7, color="gray", alpha=0.6,
    )

    plt.tight_layout()
    plt.savefig("comparison_bar_chart.png", dpi=150)
    print("wrote comparison_bar_chart.png")