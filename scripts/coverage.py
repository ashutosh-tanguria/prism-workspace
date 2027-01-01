"""Report conservative acceptance coverage from the maintained Zenith ledger."""
from pathlib import Path
import re
import sys

totals = [0, 0]
# Preserve section weights for the roadmap. Phase counts are unweighted
# row counts following the Jan 1 functional scope. R is release work.
phases = {"I": "ABCDEFGHIJMNOQ", "II": "KLP"}
counts = {key: [0, 0, 0] for key in phases}
path = Path("COMPLETION.md")
ledger = path.read_text()
rows = {}
for section in ledger.split("\n## ")[1:]:
    weight = int(re.search(r"\((\d+)\)", section)[1])
    states = [line.split(" | ")[1] for line in section.splitlines()[4:] if " | " in line]
    assert set(states) <= {"Verified", "Implemented but unverified", "In progress", "Not implemented", "Blocked"}
    done = states.count("Verified")
    built = done + states.count("Implemented but unverified")
    for i, n in enumerate([built, done]):
        totals[i] += weight * n / len(states)
    for key, letters in phases.items():
        if section[0] in letters:
            counts[key][0] += built
            counts[key][1] += done
            counts[key][2] += len(states)
    rows[section[0]] = (built / len(states), done / len(states), done, built - done,
                        states.count("In progress"), states.count("Blocked"), states.count("Not implemented"))
    print(section[0], built, done, "of", len(states))
print("Weighted implementation %.2f/100, verified %.2f/100" % tuple(totals))

for key, (built, done, total) in counts.items():
    print(f"Phase {key}: implemented {built}/{total} ({built/total:.2%}), "
          f"verified {done}/{total} ({done/total:.2%})")

if "--refresh" in sys.argv:
    assert set(rows) == set("ABCDEFGHIJKLMNOPQR")
    lines = ledger.splitlines()
    for i, line in enumerate(lines):
        match = re.match(r"^\| ([A-R])\. ", line)
        if match:
            built, done, *numbers = rows[match[1]]
            assert sum(numbers) == int(line.split("|")[2])
        elif line.startswith("| **Weighted overall**"):
            built, done = (value / 100 for value in totals)
            numbers = [sum(col) for col in list(zip(*rows.values()))[2:]]
            assert sum(numbers) == 366
        else:
            continue
        prefix = "|".join(line.split("|")[:3])
        lines[i] = f"{prefix}| {built:.2%} | {done:.2%} | " + " | ".join(map(str, numbers)) + " |"
    path.write_text("\n".join(lines) + "\n")
