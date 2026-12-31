"""Build the README figures from committed simulation outputs and search logs."""
import json
import sys
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from score import score

OUT = ROOT / "docs/images"


def canvas(title, note, height):
    return [f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 1080 {height}" width="1080" height="{height}">',
            f'<title>{title}</title><rect width="1080" height="{height}" rx="18" fill="#101e30"/>',
            '<g font-family="Arial,sans-serif" fill="#edf5fe">',
            f'<text x="42" y="48" font-size="28" font-weight="bold">{title}</text>',
            f'<text x="42" y="81" font-size="19" fill="#adbed1">{note}</text>']


def save(name, parts):
    (OUT / (name + ".svg")).write_text("\n".join(parts + ["</g></svg>"]) + "\n", encoding="utf8")


def history():
    rows = [json.loads(s) for s in (ROOT / "logs/sports.jsonl").read_text("utf8").splitlines()]
    data = [(r["id"], score(r["r"])) for r in rows if "r" in r]
    out = canvas("Sports  /  search history", f"{len(data)} scored designs · {len(rows) - len(data)} without a result · line = best score so far", 420)
    for y in range(0, 41, 10):
        h = 350 - 5.8*y
        out.append(f'<path d="M80 {h}H1030" stroke="#31445a"/><text x="40" y="{h+6}" font-size="18">{y}</text>')
    for n in (0, 100, 200, 300, rows[-1]["id"]):
        out.append(f'<text x="{80+n*2.5}" y="382" text-anchor="middle" font-size="18">{n}</text>')
    out.append('<text x="550" y="405" font-size="18">Design ID</text>')
    line, best = [], -float("inf")
    for n, value in data:
        x = 80 + n*2.5
        out.append(f'<circle cx="{x}" cy="{350-value*5.8:.2f}" r="3.6" fill="#bba7ff" opacity=".68"/>')
        best = max(best, value)
        line.append(f'{x},{350-best*5.8:.2f}')
    out.append(f'<polyline points="{" ".join(line)}" fill="none" stroke="#45efcb" stroke-width="3"/>')
    save("search-history", out)


def panels():
    out = canvas("Fabric  /  assigned modulus", "770 mL · running · first stored frame · oblique projection · fabric panels only", 545)
    palette = ["#417cbf", "#54c3de", "#42debc", "#f3cf6e", "#fe905c", "#ed5886"]
    folder = ROOT / "web/data/moves"
    levels = sorted({v for k in ("standard", "evolved") for v in
                     json.loads((folder / f"sports_{k}-run.json").read_text("utf8"))["mpa"]})
    assert len(levels) == len(palette)
    for x, k in [(270, "standard"), (810, "evolved")]:
        base = folder / f"sports_{k}-run"
        d = json.loads(base.with_suffix(".json").read_text("utf8"))
        xyz = np.fromfile(base.with_suffix(".bin"), "<u2", count=d["nodes"]*3).reshape(-1, 3)*.7/65535-.35
        faces = xyz[np.reshape(d["quad"], (-1, 4))]
        depth = faces.mean(axis=1) @ np.array([.6, .2, .8])
        for i in depth.argsort():
            pts = " ".join(f"{x+1210*(.8*a-.6*c+.02):.1f},{295-1180*(b-.12*a-.16*c):.1f}" for a, b, c in faces[i])
            color = palette[levels.index(d["mpa"][i])]
            out.append(f'<polygon points="{pts}" fill="{color}" stroke="#101e30" stroke-width=".6"/>')
        out.append(f'<text x="{x}" y="122" text-anchor="middle" font-weight="bold" font-size="22">{k.title()}</text>')
    for i, (v, c) in enumerate(zip(levels, palette)):
        out.append(f'<rect x="{38+170*i}" y="498" width="18" height="18" fill="{c}"/><text x="{65+170*i}" y="514" font-size="18">{v} MPa</text>')
    save("fabric-panels", out)


if __name__ == "__main__":
    history()
    panels()
