import argparse
import json
import pathlib
import wave

import numpy as np


TARGET_SR = 16000
WINDOW_SAMPLES = 8000   # 0.5s
HOP_SAMPLES = 2000      # 0.125s

FRAME_LEN = int(0.025 * TARGET_SR)   # 25ms
FRAME_STEP = int(0.020 * TARGET_SR)  # 20ms
NFFT = 512
NUM_MEL = 26
NUM_MFCC = 13
EPS = 1e-9


def read_wav_mono_float(path: pathlib.Path) -> tuple[np.ndarray, int]:
    with wave.open(str(path), "rb") as wf:
        ch = wf.getnchannels()
        sr = wf.getframerate()
        sw = wf.getsampwidth()
        n = wf.getnframes()
        raw = wf.readframes(n)
    if sw != 2:
        raise ValueError(f"仅支持16bit wav: {path}")
    x = np.frombuffer(raw, dtype=np.int16).astype(np.float32)
    if ch > 1:
        x = x.reshape(-1, ch)[:, 0]
    return x / 32768.0, sr


def resample_linear(x: np.ndarray, src_sr: int, dst_sr: int) -> np.ndarray:
    if src_sr == dst_sr:
        return x
    dur = len(x) / src_sr
    dst_n = int(dur * dst_sr)
    t_src = np.linspace(0, dur, len(x), endpoint=False)
    t_dst = np.linspace(0, dur, dst_n, endpoint=False)
    return np.interp(t_dst, t_src, x).astype(np.float32)


def hz_to_mel(hz: np.ndarray) -> np.ndarray:
    return 2595.0 * np.log10(1.0 + hz / 700.0)


def mel_to_hz(mel: np.ndarray) -> np.ndarray:
    return 700.0 * (10.0 ** (mel / 2595.0) - 1.0)


def mel_filterbank(sr: int, nfft: int, num_mel: int) -> np.ndarray:
    fmin, fmax = 0.0, sr / 2.0
    mels = np.linspace(hz_to_mel(np.array([fmin]))[0], hz_to_mel(np.array([fmax]))[0], num_mel + 2)
    hz = mel_to_hz(mels)
    bins = np.floor((nfft + 1) * hz / sr).astype(int)
    fb = np.zeros((num_mel, nfft // 2 + 1), dtype=np.float32)
    for m in range(1, num_mel + 1):
        l, c, r = bins[m - 1], bins[m], bins[m + 1]
        if c == l:
            c += 1
        if r == c:
            r += 1
        for k in range(l, c):
            fb[m - 1, k] = (k - l) / (c - l + EPS)
        for k in range(c, r):
            fb[m - 1, k] = (r - k) / (r - c + EPS)
    return fb


def dct_type2(x: np.ndarray, n_mfcc: int) -> np.ndarray:
    n = x.shape[1]
    k = np.arange(n_mfcc).reshape(-1, 1)
    n_idx = np.arange(n).reshape(1, -1)
    basis = np.cos(np.pi / n * (n_idx + 0.5) * k).astype(np.float32)
    return x @ basis.T


def extract_feature28(win: np.ndarray, mel_fb: np.ndarray) -> np.ndarray:
    if len(win) < FRAME_LEN:
        pad = np.zeros(FRAME_LEN, dtype=np.float32)
        pad[:len(win)] = win
        win = pad

    frames = []
    for st in range(0, len(win) - FRAME_LEN + 1, FRAME_STEP):
        frm = win[st:st + FRAME_LEN]
        frm = frm * np.hamming(FRAME_LEN).astype(np.float32)
        spec = np.fft.rfft(frm, n=NFFT)
        pwr = (np.abs(spec) ** 2).astype(np.float32)
        frames.append(pwr)
    S = np.stack(frames, axis=0)  # [T, F]

    freqs = np.fft.rfftfreq(NFFT, 1 / TARGET_SR).astype(np.float32)
    mean_spec = np.mean(S, axis=0) + EPS
    peak_freq = float(freqs[np.argmax(mean_spec)])
    centroid = float(np.sum(freqs * mean_spec) / np.sum(mean_spec))

    mel_energy = S @ mel_fb.T
    log_mel = np.log(mel_energy + EPS)
    mfcc = dct_type2(log_mel, NUM_MFCC)  # [T, 13]

    mfcc_mean = np.mean(mfcc, axis=0)
    mfcc_std = np.std(mfcc, axis=0)
    feat = np.concatenate(([peak_freq, centroid], mfcc_mean, mfcc_std)).astype(np.float32)
    return feat


def windows(x: np.ndarray) -> list[np.ndarray]:
    if len(x) < WINDOW_SAMPLES:
        pad = np.zeros(WINDOW_SAMPLES, dtype=np.float32)
        pad[:len(x)] = x
        return [pad]
    out = []
    for st in range(0, len(x) - WINDOW_SAMPLES + 1, HOP_SAMPLES):
        out.append(x[st:st + WINDOW_SAMPLES])
    return out


def load_dataset(ds_dir: pathlib.Path, meta_rel: str) -> tuple[np.ndarray, np.ndarray]:
    meta = json.loads((ds_dir / meta_rel).read_text(encoding="utf-8"))
    mel_fb = mel_filterbank(TARGET_SR, NFFT, NUM_MEL)
    xs, ys = [], []
    for item in meta["files"]:
        wav_path = ds_dir / item["category"] / item["path"]
        if not wav_path.exists():
            continue
        y = 1 if item["label"]["label"] == "miao" else 0
        x, sr = read_wav_mono_float(wav_path)
        x = resample_linear(x, sr, TARGET_SR)
        for w in windows(x):
            xs.append(extract_feature28(w, mel_fb))
            ys.append(y)
    return np.vstack(xs), np.array(ys, dtype=np.float32)


def train_lr(x: np.ndarray, y: np.ndarray, lr: float = 0.05, epochs: int = 800) -> tuple[np.ndarray, float]:
    n, d = x.shape
    w = np.zeros(d, dtype=np.float32)
    b = 0.0
    for _ in range(epochs):
        z = x @ w + b
        p = 1 / (1 + np.exp(-np.clip(z, -20, 20)))
        dz = p - y
        w -= lr * (x.T @ dz) / n
        b -= lr * float(np.mean(dz))
    return w, b


def pick_threshold(p: np.ndarray, y: np.ndarray) -> float:
    best_thr, best_f1 = 0.5, -1.0
    for thr in np.linspace(0.1, 0.9, 81):
        pred = (p >= thr).astype(np.int32)
        tp = np.sum((pred == 1) & (y == 1))
        fp = np.sum((pred == 1) & (y == 0))
        fn = np.sum((pred == 0) & (y == 1))
        pre = tp / max(tp + fp, 1)
        rec = tp / max(tp + fn, 1)
        f1 = 2 * pre * rec / max(pre + rec, 1e-9)
        if f1 > best_f1:
            best_f1 = f1
            best_thr = float(thr)
    return best_thr


def write_header(path: pathlib.Path, mean: np.ndarray, std: np.ndarray, w: np.ndarray, b: float, thr: float) -> None:
    def arr(a: np.ndarray) -> str:
        return ", ".join(f"{v:.8f}f" for v in a.tolist())
    txt = f"""#pragma once
// auto-generated by train_meow_feature28_model.py
static const int MEOW28_DIM = {len(mean)};
static const float MEOW28_MEAN[MEOW28_DIM] = {{{arr(mean)}}};
static const float MEOW28_STD[MEOW28_DIM] = {{{arr(std)}}};
static const float MEOW28_W[MEOW28_DIM] = {{{arr(w)}}};
static const float MEOW28_B = {b:.8f}f;
static const float MEOW28_THRESHOLD = {thr:.8f}f;
"""
    path.write_text(txt, encoding="utf-8")


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--dataset-dir", default="e:/singlechip/esp32/sound-recognition-on-esp32-r-export")
    parser.add_argument("--meta", default="training/info.labels")
    parser.add_argument("--output", default="e:/singlechip/esp32/esp32_meow_detector/meow_feature28_model.h")
    args = parser.parse_args()

    x, y = load_dataset(pathlib.Path(args.dataset_dir), args.meta)
    mean = x.mean(axis=0)
    std = x.std(axis=0) + 1e-6
    xz = (x - mean) / std

    idx = np.arange(len(xz))
    np.random.seed(42)
    np.random.shuffle(idx)
    sp = int(0.8 * len(idx))
    tr, va = idx[:sp], idx[sp:]
    w, b = train_lr(xz[tr], y[tr])
    p = 1 / (1 + np.exp(-np.clip(xz[va] @ w + b, -20, 20)))
    thr = pick_threshold(p, y[va])
    write_header(pathlib.Path(args.output), mean, std, w, b, thr)
    print(f"[OK] samples={len(x)} miao={(y==1).sum()} noise={(y==0).sum()}")
    print(f"[OK] threshold={thr:.3f}")
    print(f"[OK] header={args.output}")


if __name__ == "__main__":
    main()
