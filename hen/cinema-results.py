# Prints "test: status" per test, sorted, from the output of `mgba-cinema -v`
# (nxlink output works too). Diff two runs to compare them:
#   python3 hen/cinema-results.py mac.txt > mac.results
#   python3 hen/cinema-results.py switch2.txt > switch2.results
#   diff mac.results switch2.results
import re, sys
STAT = {"pass", "fail", "xfail", "xpass", "error", "skip"}
res, cur = {}, None
for line in open(sys.argv[1], errors="replace"):
    line = line.replace("\r", "").rstrip("\n")
    m = re.match(r"^((?:gba|gb)\.[^:]+): (.*)$", line)
    if m:
        cur = m.group(1)
        if m.group(2).strip() in STAT:
            res[cur] = m.group(2).strip(); cur = None
        continue
    if cur and line.strip() in STAT:
        res[cur] = line.strip(); cur = None
for k in sorted(res):
    print(f"{k}: {res[k]}")
