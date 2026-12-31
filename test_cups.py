"""カップごとの運動データの整合性を確認する（GPU不要）。"""
import argparse
import json
from pathlib import Path

import numpy as np

import model as M
from check_article import EXPECTED, WEB


def read(key, name, move):
    folder = WEB / "moves" if key == "l" else WEB / key / "moves"
    stem = name + "-" + move
    if stem not in json.loads((folder / "index.json").read_text("utf8")):
        raise ValueError(f"{stem} が一覧にありません")
    info = json.loads((folder / (stem + ".json")).read_text("utf8"))
    frames = np.fromfile(folder / (stem + ".bin"), dtype="<u2").reshape(info["frames"], info["nodes"], 3)
    if frames.min() == 0 or frames.max() == 65535:
        raise ValueError("表示用の座標が範囲外です")
    full = (key in ("h", "i", "j") and move != "run") or (key in ("f","g") and move == "jump")
    if info["frames"] != (60 if full else 30) or len(info["chest"]) != len(frames):
        raise ValueError("フレーム数が違います")
    if name != "none":
        if info["id"] != EXPECTED[name][0]:
            raise ValueError("設計番号が違います")
        for field in ("quad", "chain", "back"):
            ids = np.asarray(info[field])
            if ids.min() < M.NX * M.NY or ids.max() >= info["nodes"]:
                raise ValueError("布の節点番号が範囲外です")
        if not np.isfinite([info[k] for k in ("sway", "root", "strap_kpa", "tight")]).all():
            raise ValueError("評価値が有限ではありません")
    return info, frames


def check(keys, all_moves, selected=None):
    # export.py の体番号11に合わせ、胴座標での先端の動きを確認。
    M.set_side(M.random_side(np.random.default_rng(11))[0])
    seen = set()
    for key in keys:
        M.set_size(key)
        body = M.Body()
        moves = "walk up down run fast jump".split() if all_moves and key not in ("s","m") else ["run"]
        moves = selected or moves
        for move in moves:
            for name in ("none", *EXPECTED):
                info, frames = read(key, name, move)
                tip = frames[:, np.array(body.tip)-body.off].astype(float) * (700/65535)
                motion = np.diff(tip, axis=0)
                if motion.tobytes() in seen or np.ptp(tip, axis=0).max() < .1:
                    raise ValueError(f"{key}/{move}/{name}: 重複または静止した軌跡です")
                seen.add(motion.tobytes())
                # 評価は60コマ・表示は30または60コマ。双方を10Hzで低域通過した後の幅を比較。
                freq = np.arange(len(tip)//2 + 1) / info["period"]
                spectrum = np.fft.rfft(tip, axis=0)
                filtered = np.fft.irfft(spectrum/(1+(freq/10)**4)[:, None, None], axis=0)
                if not np.allclose(np.ptp(filtered, axis=0), info["mm"], atol=1, rtol=.05):
                    raise ValueError(f"{key}/{move}/{name}: 記録された変位と立体が一致しません")
                if name == "none":
                    bare = np.linalg.norm(info["mm"], axis=1)
                else:
                    sway = 100*(1 - np.linalg.norm(info["mm"], axis=1)/bare).mean()
                    if abs(sway-info["sway"]) > .5:
                        raise ValueError(f"{key}/{move}/{name}: 同じサイズの基準値と一致しません")
        print(f"{key}: {len(moves)}運動 × 5型 OK")
    print(f"計 {len(seen)} 組を確認")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("sizes", nargs="*", help="確認するサイズ（省略時は全サイズ）")
    parser.add_argument("--all-moves", action="store_true", help="小・中以外は6運動を確認")
    parser.add_argument("--moves", nargs="+", choices=M.MOVES)
    args = parser.parse_args()
    check(args.sizes or list(M.SIZES), args.all_moves, args.moves)
