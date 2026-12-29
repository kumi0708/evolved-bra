"""Save the initialized FEM state, never simulation frames, for native integration."""
from pathlib import Path
import sys
import numpy as np

root = Path(__file__).resolve().parent
sys.path.insert(0, str(root.parent))
import multi, model as M, run as R
from pick import pick

out = root / "States"
out.mkdir(exist_ok=True)

def write(path, *blocks):
    tmp = path.with_suffix(".tmp")
    with tmp.open("wb") as f:
        f.write(b"FEM1")
        for a in blocks:
            if hasattr(a, "numpy"):
                a = a.numpy()
            a = np.ascontiguousarray(a)
            assert a.dtype in (np.float32, np.int32)
            f.write(a.nbytes.to_bytes(4, "little"))
            a.tofile(f)
    tmp.replace(path)

def save(key, s):
    s.v.zero_()
    data = [s.x, s.X0, s.m, s.fixed, *s.hex, *s.mem]
    if s.contact:
        c, t, b = s.contact, s.strap, s.back
        data += [*s.spr, *s.con, *s.st, s.stick, *s.bk[:3],
                 np.array([c["gap"], c["kp"], c["cp"], c["fric"], t["R"], t["fric"],
                           *s.bk[3], b["gap"], b["fric"]], np.float32),
                 np.array(s.bk[2].shape, np.int32)]
    write(out / (key+".fem"), *data)
    # Independent reference after a short run, for the C++ regression test.
    M.set_move("run")
    s.set_pose(M.run_motion(s.dt, 2*M.STEP_T))
    if s.strap and M.GIRDLE_ON:
        s.set_girdle(M.girdle(s.dt, 2*M.STEP_T))
    s.run(20)
    write(out / (key+".check"), s.x, s.v)
    print(key, flush=True)

for move in ["run","walk","up","down","fast","jump"]:
    M.set_move(move)
    T = 2*M.STEP_T
    tab = M.run_motion(R.DT,T)
    gir = M.girdle(R.DT,T) if M.GIRDLE_ON else [np.zeros((1,2,3))]*2
    write(out / (move+".motion"), np.column_stack(tab).astype("f"), *(x.astype("f") for x in gir))
for size in "lms":
    scene = multi.Scene("11", [], quick=False, size=size)
    s = R.bare(scene.b, scene.X)
    s.x.assign(scene.lv[-1].astype("f"))
    s.set(g=R.G)
    save(size+"-none",s)
    for kind in ("sports","regular"):
        for name, entry in pick(kind).items():
            if name not in ("standard", "evolved"):
                continue
            s, _ = scene.dress(entry["g"])
            save(size+"-"+kind+"_"+name, s)
