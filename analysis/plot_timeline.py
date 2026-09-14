import re, sys
import matplotlib.pyplot as plt

pat = re.compile(r"MLFQTRACE pid=(\d+) tick=(\d+) queue=(\d+)")

events = []  #pid, tick, queue
with open(sys.argv[1]) as f:
    for line in f:
        m = pat.search(line)
        if m:
            pid, tick, queue = map(int, m.groups())
            events.append((pid, tick, queue))

pids = sorted(set(e[0] for e in events))
colors = plt.cm.tab10.colors

plt.figure(figsize=(10, 5))
for i, pid in enumerate(pids):
    pts = [(t, q) for (p, t, q) in events if p == pid]
    pts.sort()
    xs = [t for t, q in pts]
    ys = [q for t, q in pts]
    plt.step(xs, ys, where="post", marker="o", label=f"pid {pid}",
              color=colors[i % len(colors)])

plt.gcf().text(
        0.99, 0.01,
        "abhipsa.mishra",
        ha="right", va="bottom", fontsize=7, color="gray", alpha=0.6,
)


plt.xlabel("Ticks since scheduler start")
plt.ylabel("Queue ID")
plt.yticks([0, 1, 2, 3])
plt.gca().invert_yaxis()  # queue 0 (highest) at top
plt.title("MLFQ: process queue over time")
plt.legend()
plt.tight_layout()
plt.savefig("mlfq_timeline.png", dpi=150)
print("wrote mlfq_timeline.png")