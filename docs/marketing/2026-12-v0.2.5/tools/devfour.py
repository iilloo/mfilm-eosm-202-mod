#!/usr/bin/env python3
"""Develop chosen CR2s with chosen films through M-Film's own darkroom (devtest), as pictures.py does.

    python3 devfour.py TREE OUTDIR raw1.CR2:film1 raw2.CR2:film2 ...

TREE is an M-Film checkout with ml-dev/filmos/sim/out/devtest built and the Film-Luts fetched.
Writes OUTDIR/<film>.jpg (Large print). Read-only on TREE.
"""
import os, subprocess, sys, tempfile, shutil
from pathlib import Path

tree, outdir = Path(sys.argv[1]), Path(sys.argv[2])
pairs = [a.rsplit(":", 1) for a in sys.argv[3:]]
tools = tree / "ml-dev/filmos/tools"
devtest = tree / "ml-dev/filmos/sim/out/devtest"
outdir.mkdir(parents=True, exist_ok=True)
if pairs and pairs[0][0] == "--list":
    sys.path.insert(0, str(tools))
    from genfilms import FILMS
    print(" ".join(FILMS))
    sys.exit()
with tempfile.TemporaryDirectory() as tmp:
    tmp = Path(tmp)
    films = tmp / "FOSFILMS.BIN"
    for cmd in ([sys.executable, str(tools / "genfilms.py"), str(films)],
                [sys.executable, str(tools / "gentables.py"), str(tmp / "T"), "--films", str(films), "--devtest", str(devtest)]):
        r = subprocess.run(cmd, capture_output=True, text=True, cwd=tools)
        if r.returncode:
            sys.exit((r.stderr or r.stdout).strip())
    for raw, key in pairs:
        f = tmp / "frame.CR2"
        if f.exists() or f.is_symlink():
            f.unlink()
        os.symlink(Path(raw).resolve(), f)
        r = subprocess.run([str(devtest), "-f", key, "frame.CR2", "o.fop"], cwd=tmp, capture_output=True, text=True,
                           env=dict(os.environ, FOS_FILMS="FOSFILMS.BIN", FOS_LUT_DIR="T", FOS_SIZE="2", FOS_JPEG=key + ".jpg"))
        if r.returncode or not (tmp / (key + ".jpg")).exists():
            print(f"FAIL {raw} {key}: {r.stderr.strip()} {r.stdout.strip()}")
            continue
        shutil.copy(tmp / (key + ".jpg"), outdir / (key + ".jpg"))
        print("ok", key, r.stdout.strip())
