"""
download_data.py - Tai du lieu (co cache, chay lai khong tai lai).

  - PhysioNet/CinC Challenge 2017: training2017.zip (~99 MB) + REFERENCE-v3.csv
    -> ml/data/cinc2017/training2017/A00001.{hea,mat} ..., ml/data/cinc2017/REFERENCE-v3.csv
  - MIT-BIH Arrhythmia (mitdb): co chu thich tung nhip -> dung kiem chung tim dinh R
    -> ml/data/mitdb/

Dung:  python ml/download_data.py [--no-mitdb]
"""
import argparse
import os
import sys
import urllib.request
import zipfile

ROOT = os.path.dirname(os.path.abspath(__file__))
DATA = os.path.join(ROOT, "data")
CINC_BASE = "https://physionet.org/files/challenge-2017/1.0.0/"
CINC_DIR = os.path.join(DATA, "cinc2017")
MITDB_DIR = os.path.join(DATA, "mitdb")

# 20 ban ghi MIT-BIH dung de kiem chung (du loai nhip, gom ca AF: 201, 202, 203, 210, 219, 221, 222)
MITDB_RECORDS = ["100", "101", "103", "105", "106", "108", "112", "113", "115", "116",
                 "117", "119", "121", "122", "201", "202", "203", "210", "219", "221"]


def fetch(url, dst):
    if os.path.exists(dst) and os.path.getsize(dst) > 0:
        print(f"[cache] {os.path.relpath(dst, ROOT)}")
        return
    os.makedirs(os.path.dirname(dst), exist_ok=True)
    tmp = dst + ".part"
    print(f"[tai]   {url}")
    with urllib.request.urlopen(url) as r, open(tmp, "wb") as f:
        total = int(r.headers.get("Content-Length", 0))
        done = 0
        while True:
            chunk = r.read(1 << 20)
            if not chunk:
                break
            f.write(chunk)
            done += len(chunk)
            if total:
                print(f"\r        {done / 1e6:6.1f} / {total / 1e6:.1f} MB", end="", flush=True)
    print()
    os.replace(tmp, dst)


def get_cinc():
    zip_path = os.path.join(CINC_DIR, "training2017.zip")
    fetch(CINC_BASE + "training2017.zip", zip_path)
    fetch(CINC_BASE + "REFERENCE-v3.csv", os.path.join(CINC_DIR, "REFERENCE-v3.csv"))
    out = os.path.join(CINC_DIR, "training2017")
    if not os.path.exists(os.path.join(out, "A00001.hea")):
        print("[giai nen] training2017.zip")
        with zipfile.ZipFile(zip_path) as z:
            z.extractall(CINC_DIR)
    n = len([f for f in os.listdir(out) if f.endswith(".hea")])
    print(f"CinC 2017: {n} ban ghi")


def get_mitdb():
    import wfdb
    missing = [r for r in MITDB_RECORDS if not os.path.exists(os.path.join(MITDB_DIR, r + ".atr"))]
    if missing:
        print(f"[tai] mitdb {len(missing)} ban ghi")
        wfdb.dl_database("mitdb", MITDB_DIR, records=missing)
    else:
        print("[cache] mitdb")
    print(f"MIT-BIH: {len(MITDB_RECORDS)} ban ghi")


if __name__ == "__main__":
    ap = argparse.ArgumentParser()
    ap.add_argument("--no-mitdb", action="store_true")
    a = ap.parse_args()
    get_cinc()
    if not a.no_mitdb:
        get_mitdb()
    sys.exit(0)
