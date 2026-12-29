"""原記事の表5〜7と出力を照合する。GPU は使わない。"""
import argparse
import json
import math
from pathlib import Path
from statistics import mean

BASE = Path(__file__).resolve().parent
WEB = BASE / "web/data"
MOVES = ("walk", "up", "down", "run", "fast", "jump")
# Yu-muimi「揺れの抑制と低い締め付けを両立するブラ設計の探索」表5〜7
# https://yu.muimiapps.com/writing/evolved-bra
# 採用番号、揺れと負荷の減少率、肩 kPa、運動別の揺れの減少率
EXPECTED = {
    "sports_standard": (0, 58, 39, 2.7, [63, 73, 60, 56, 53, 41]),
    "sports_evolved": (306, 59, 53, 1.8, [64, 74, 61, 57, 55, 46]),
    "regular_standard": (0, 33, 29, 4.6, [49, 58, 45, 14, 12, 16]),
    "regular_evolved": (368, 33, 30, 2.7, [48, 59, 46, 15, 12, 20]),
}


def read(path):
    return json.loads(path.read_text(encoding="utf8"))


def check_table(table):
    import design_full
    import design_bra_full
    from pick import pick

    errors = []

    def compare(label, actual, expected, tolerance=0):
        if not math.isclose(actual, expected, rel_tol=0, abs_tol=tolerance):
            errors.append(f"{label}: {actual} (基準 {expected} ± {tolerance})")

    for name, (idx, sway, root, shoulder, motions) in EXPECTED.items():
        kind, variant = name.split("_")
        entry = pick(kind)[variant]
        row = table[name]
        compare(name + " 採用番号", entry["id"], idx)
        compare(name + " 出力番号", row["id"], idx)
        if kind == "sports":
            d = design_full.decode(entry["g"])
            compare(name + " ひも幅 mm", 1000*d["strap_w"], 40 if idx == 0 else 49, .5)
            compare(name + " きつさ", row["tight"], 1 if idx == 0 else .49, .005)
        else:
            d = design_bra_full.decode(entry["g"])
            compare(name + " ワイヤー", d["wire"], 2 if idx == 0 else 0)
        for field, target in (("sway", sway), ("root", root)):
            value = mean(row["moves"][move][field] for move in MOVES)
            compare(name + " 平均 " + field, row[field], value, 1e-8)
            # 52.49894% は原記事の表5で 53%。小数第1位での丸めを考慮。
            compare(name + " " + field, value, target, .55)
        compare(name + " 肩 kPa", row["strap_kpa"], shoulder, .05)
        for move, expected in zip(MOVES, motions):
            compare(name + " " + move, row["moves"][move]["sway"], expected, .5)
        print(f"{name}: 揺れ減 {row['sway']:.2f}%  負荷減 {row['root']:.2f}%  "
              f"きつさ {row['tight']:.2f}  肩 {row['strap_kpa']:.2f} kPa")
    return errors


def check_viewer():
    errors = []
    reference = read(WEB / "six_moves.json")
    for size in ("s", "m", "l"):
        folder = (WEB if size == "l" else WEB / size) / "moves"
        index = read(folder / "index.json")
        for move in MOVES if size == "l" else ("run",):
            for name in ("none", *EXPECTED):
                key = name + "-" + move
                path = folder / (key + ".bin")
                if key not in index or not path.exists() or not path.with_suffix(".json").exists():
                    errors.append(f"不足: {path}")
                    continue
                data = read(path.with_suffix(".json"))
                if path.stat().st_size != 6 * data["nodes"] * data["frames"] or len(data["chest"]) != data["frames"]:
                    errors.append(f"フレーム数不一致: {path}")
                if name == "none":
                    continue
                if data["id"] != EXPECTED[name][0]:
                    errors.append(f"採用番号不一致: {path}")
                if size == "l":
                    ref = reference[name]
                    for field, tolerance in (("sway", 1), ("root", 1), ("tight", .05), ("strap_kpa", .1)):
                        target = ref["moves"][move][field] if field in ("sway", "root") else ref[field]
                        if not math.isclose(data[field], target, abs_tol=tolerance):
                            errors.append(f"{key} {field}: {data[field]} (公開値 {target})")
    return errors


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--viewer", action="store_true", help="公開用の全40組も検査")
    parser.add_argument("--table", type=Path, default=BASE / "results/six_moves.json")
    args = parser.parse_args()
    differences = check_table(read(args.table))
    if args.viewer:
        differences.extend(check_viewer())
    if differences:
        raise SystemExit("\n".join(differences))
    print("照合完了")
