"""Ticks per part of the play script, from out-vm/play. usage: stats.py [folder]"""
import re, sys, os
d = sys.argv[1] if len(sys.argv) > 1 else 'out-vm/play'; parts = {}; order = []
for l in open(d + '/client.txt', errors='replace'):
    m = re.match(r'(START|END) (\S+) (\d+) (.*)', l)
    if m: parts.setdefault(m.group(2), []).append(int(m.group(3))); order += [m.group(2)] if m.group(1) == 'START' else []
rows = [list(map(int, l.split(','))) for l in open(d + '/ticks.csv') if l.count(',') == 7 and l.endswith('\n')]
print('%-10s %6s %8s %8s %8s %8s %8s %8s %9s %9s %7s %6s' % ('part', 'ticks', 'mean ms', 'median', 'p95', 'worst', 'made KB', 'live KB', 'calls k', 'clean ms', 'reads', 'KB'))
for p in order:
    r = [x for x in rows if parts[p][0] < x[0] <= parts[p][1]]
    if not r: continue
    t = sorted(x[1] / 1000 for x in r); n = len(t)
    print('%-10s %6d %8.2f %8.2f %8.2f %8.2f %8.0f %8d %9.1f %9.1f %7.1f %6.0f' % (p, n, sum(t) / n, t[n // 2], t[int(n * .95)], t[-1], sum(x[2] for x in r) / n / 1024, r[-1][3], sum(x[4] for x in r) / n / 1000, max(x[5] for x in r) / 1000, sum(x[6] for x in r) / n, sum(x[7] for x in r) / n / 1024))
print('all: %d ticks, longest %.1f ms, longest clean-up %.1f ms, most kept %d KB' % (len(rows), max(x[1] for x in rows) / 1000, max(x[5] for x in rows) / 1000, max(x[3] for x in rows)))
