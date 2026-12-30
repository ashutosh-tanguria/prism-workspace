"""Report conservative acceptance coverage from the maintained Zenith ledger."""
from pathlib import Path
import re

totals = [0, 0]
for section in Path("COMPLETION.md").read_text().split("\n## ")[1:]:
    weight = int(re.search(r"\((\d+)\)", section)[1])
    states = [line.split(" | ")[1] for line in section.splitlines()[4:] if " | " in line]
    assert set(states) <= {"Verified", "Implemented but unverified", "In progress", "Not implemented", "Blocked"}
    done = states.count("Verified")
    built = done + states.count("Implemented but unverified")
    for i, n in enumerate([built, done]):
        totals[i] += weight * n / len(states)
    print(section[0], built, done, "of", len(states))
print("Weighted implementation %.2f/100, verified %.2f/100" % tuple(totals))
