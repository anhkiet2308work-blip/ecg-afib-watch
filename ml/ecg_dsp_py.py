"""
ecg_dsp_py.py - Goi thu vien C lib/ecg_dsp tu Python qua ctypes.

Python dung DUNG ma C chay tren firmware -> dac trung huan luyen va dac trung tren
thiet bi giong het nhau. DLL tu bien dich lai khi file .c/.h thay doi.
"""
import ctypes
import glob
import os
import shutil
import subprocess
import sys

import numpy as np

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC_DIR = os.path.join(ROOT, "lib", "ecg_dsp", "src")
BUILD_DIR = os.path.join(ROOT, "build")
LIB_PATH = os.path.join(BUILD_DIR, "ecg_dsp.dll" if sys.platform == "win32" else "libecg_dsp.so")

FS = 300
MAX_BEATS = 256
FEATURE_NAMES = ["hr", "mean_rr", "sdnn", "rmssd", "pnn50", "cv", "shannon",
                 "sampen", "mad", "drr_rel", "n_beats", "sqi"]
N_FEATURES = len(FEATURE_NAMES)
QUALITY_FLAGS = {1: "lead_off", 2: "saturated", 4: "too_few_beats", 8: "too_many_beats",
                 16: "rr_outliers", 32: "low_sqi"}

# Cung co bien dich voi firmware: tat FMA de float giong nhau giua PC va ESP32
CFLAGS = ["-std=c99", "-O2", "-ffp-contract=off", "-Wall", "-Wextra", "-shared"]


def _find_gcc():
    gcc = shutil.which("gcc")
    if gcc:
        return gcc
    pat = os.path.expandvars(r"%LOCALAPPDATA%\Microsoft\WinGet\Packages\BrechtSanders.WinLibs*\mingw64\bin\gcc.exe")
    hits = glob.glob(pat)
    if hits:
        return hits[0]
    raise RuntimeError("Khong tim thay gcc (cai WinLibs: winget install BrechtSanders.WinLibs.POSIX.UCRT)")


def build(force=False):
    srcs = sorted(glob.glob(os.path.join(SRC_DIR, "*.c")))
    deps = srcs + glob.glob(os.path.join(SRC_DIR, "*.h"))
    if not force and os.path.exists(LIB_PATH):
        if os.path.getmtime(LIB_PATH) >= max(os.path.getmtime(d) for d in deps):
            return LIB_PATH
    os.makedirs(BUILD_DIR, exist_ok=True)
    gcc = _find_gcc()
    env = dict(os.environ)
    env["PATH"] = os.path.dirname(gcc) + os.pathsep + env.get("PATH", "")
    cmd = [gcc] + CFLAGS + ["-o", LIB_PATH] + srcs + ["-lm"]
    subprocess.run(cmd, check=True, env=env)
    return LIB_PATH


_lib = None


def _load():
    global _lib
    if _lib is None:
        path = build()
        if sys.platform == "win32":
            os.add_dll_directory(os.path.dirname(_find_gcc()))
        _lib = ctypes.CDLL(path)
        f = _lib.ecg_analyze_flat
        fp = ctypes.POINTER(ctypes.c_float)
        f.argtypes = [fp, ctypes.c_int, ctypes.c_float, ctypes.c_float, fp, fp,
                      ctypes.POINTER(ctypes.c_int), ctypes.c_int, fp, ctypes.POINTER(ctypes.c_uint32)]
        f.restype = ctypes.c_int
    return _lib


def analyze(x, lead_off_frac=0.0, sat_frac=0.0):
    """Phan tich 1 cua so ECG (300 Hz). Tra ve dict: r_idx, features, quality, filt."""
    lib = _load()
    x = np.ascontiguousarray(x, dtype=np.float32)
    n = len(x)
    filt = np.zeros(n, np.float32)
    work = np.zeros(n, np.float32)
    r = np.zeros(MAX_BEATS, np.int32)
    feat = np.zeros(N_FEATURES, np.float32)
    q = ctypes.c_uint32(0)
    fp = ctypes.POINTER(ctypes.c_float)
    nr = lib.ecg_analyze_flat(x.ctypes.data_as(fp), n, lead_off_frac, sat_frac,
                              filt.ctypes.data_as(fp), work.ctypes.data_as(fp),
                              r.ctypes.data_as(ctypes.POINTER(ctypes.c_int)), MAX_BEATS,
                              feat.ctypes.data_as(fp), ctypes.byref(q))
    return {"r_idx": r[:min(nr, MAX_BEATS)].copy(), "features": feat, "quality": int(q.value), "filt": filt}


def quality_names(q):
    return [name for bit, name in QUALITY_FLAGS.items() if q & bit] or ["ok"]


if __name__ == "__main__":
    # Thu nhanh: ECG gia lap 75 bpm
    t = np.arange(30 * FS) / FS
    x = np.zeros_like(t)
    for tb in np.arange(0.5, 30, 0.8):
        x += np.exp(-((t - tb) ** 2) / (2 * 0.01 ** 2))
    res = analyze(x)
    print("so dinh R:", len(res["r_idx"]), "| chat luong:", quality_names(res["quality"]))
    print(dict(zip(FEATURE_NAMES, np.round(res["features"], 4))))
