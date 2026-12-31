"""Build the bilingual READMEs' running chart from the exported FEM results."""
import json
from pathlib import Path

root = Path(__file__).resolve().parent
svg = ['<svg xmlns="http://www.w3.org/2000/svg" width="1080" height="530" viewBox="0 0 1080 530">',
       '<rect width="1080" height="530" rx="18" fill="#101d2a"/>',
       '<g font-family="Arial,sans-serif" fill="#f7fafc">']


def label(x, y, value, size=19, color="#f7fafc"):
    svg.append(f'<text x="{x}" y="{y}" font-size="{size}" fill="{color}">{value}</text>')


label(32, 45, "Running   /   Sports Evolved   #306", 28)
label(32, 76, "Body 11     •     Relative to unsupported motion at each size     •     Standing pressure", 17, "#adc7d8")
heads = ["Cup", "Sway reduction", "Root load reduction", "Tightness", "Shoulder (kPa)"]
for x, title in zip([32, 115, 365, 620, 833], heads):
    label(x, 121, title)
for i, cup in enumerate("cdefghij"):
    r = json.loads((root / f"web/data/{cup}/moves/sports_evolved-run.json").read_text("utf8"))
    y = 162 + i * 43
    label(40, y, cup.upper(), 22)
    for x, field, scale, color in zip([115, 365, 620, 833], ["sway", "root", "tight", "strap_kpa"],
                                      [60, 60, 1, 3], ["#50d7c7", "#8bb9fb", "#f0bd70", "#f0bd70"]):
        v = r[field]
        w = 130 * v / scale
        svg.append(f'<path d="M{x} {y-7}h130" stroke="#2b4051" stroke-width="12"/>')
        svg.append(f'<path d="M{x} {y-7}h{w:.2f}" stroke="{color}" stroke-width="12"/>')
        label(x+142, y, f"{v:.1f}%" if scale == 60 else f"{v:.2f}")
label(32, 505, "Bar scales     0–60% for reductions     /     0–1 for tightness     /     0–3 kPa for shoulder pressure", 17, "#adc7d8")
svg.append("</g></svg>")
(root / "docs/images/cups.svg").write_text("\n".join(svg)+"\n", encoding="utf8")
