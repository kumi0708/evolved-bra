"""ビューア用に、左右差を加える前の立位モデルからカップの目安を確認する。"""
import json
from pathlib import Path
import numpy as np
from scipy.spatial import ConvexHull
import model as M

def girth(front, back, y):
    # 水平面が交差する体表を拾い、メジャーが谷間をまたぐ周長を求める。
    low, high = front[:-1], front[1:]
    hit = (low[:,:,1] > y) != (high[:,:,1] > y)
    a, b = low[hit], high[hit]
    p = a + (b-a)*((y-a[:,1])/(b[:,1]-a[:,1]))[:,None]
    t = np.array(back["t"])
    r = np.array([np.interp(y,back["y"],v) for v in np.array(back["r"]).T])
    outline = np.column_stack((np.r_[p[:,0],r*np.sin(t)],np.r_[p[:,2],r*np.cos(t)]))
    return ConvexHull(outline).area*100

# 旧ビューアのスライダーの位置を保つための目盛。C以降の値は体積を表さない。
TICKS = dict(s=310, m=515, l=770, c=785, d=805, e=830, f=855, g=885, h=920, i=955, j=995)


def verify():
    back = json.loads((Path(__file__).parent / "web/data/body.json").read_text("utf8"))["back"]
    M.set_side()
    grids = {}
    for size, tick in TICKS.items():
        M.set_size(size)
        grids[tick] = M.Body().skin0
    under = girth(grids[TICKS["l"]], back, -.11)
    print(f"Under {under:.2f} cm")
    previous = None
    for tick in range(310, 996, 5):
        if tick in grids:
            grid = grids[tick]
        else:
            low = max(k for k in grids if k < tick)
            high = min(k for k in grids if k > tick)
            grid = grids[low] + (grids[high]-grids[low]) * ((tick-low)/(high-low))
        top = max(girth(grid, back, y) for y in np.arange(-.115, .061, .003))
        diff = top-under
        cup = max(0, round((diff-7.5)/2.5))
        if previous != cup or tick in grids:
            print(tick, round(diff, 2), "AA" if cup == 0 else chr(64+cup), "*" if tick in grids else "")
        if tick in grids and list(grids).index(tick) != cup:
            raise ValueError(f"カップの目安と胸囲差が一致しません: {tick}")
        previous = cup


if __name__ == "__main__":
    verify()
