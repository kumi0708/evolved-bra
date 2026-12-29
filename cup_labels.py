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

def preview(grid, ml):
    # web/volume.js の previewSize と同じ前面の変形
    x,y,z = grid.T
    height = 1-M.smooth((abs(y)-.05)/.10)
    w = (np.cbrt(ml/770)-1)*height*M.smooth((z-.012)/.07)*M.smooth((np.hypot(x*.70,z)-.101)/.069)
    return np.array([x+w*x*.42, y+w*(y*.54-.061), z+w*(.066+.94*np.maximum(0,z-.09))]).T

def main():
    back = json.loads((Path(__file__).parent / "web/data/body.json").read_text("utf8"))["back"]
    grids = []
    for key in ["s","m","l"]:
        M.set_size(key)
        grids.append(M.Body().stand[-M.NX*M.NY:].reshape(M.NY,M.NX,3))
    under = girth(grids[-1],back,-.11)
    print(f"Under {under:.2f} cm")
    previous = None
    for ml in [*range(310,771,5),*range(800,3001,50)]:
        if ml<=770:
            other, end = (grids[0],310) if ml<515 else (grids[2],770)
            grid = grids[1]+(other-grids[1])*(ml-515)/(end-515)
        else:
            grid = preview(grids[-1],ml)
        top = max(girth(grid,back,y) for y in np.arange(-.115,.061,.003))
        cup = max(0,round((top-under-7.5)/2.5))
        if previous!=cup or ml in (515,770,3000):
            print(ml, round(top-under,2), "AA" if cup==0 else chr(64+cup))
        previous = cup

if __name__=="__main__":
    main()
