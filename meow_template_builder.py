import argparse
import json
import pathlib
import subprocess
import wave
from typing import List

import numpy as np


TARGET_SR = 16000
FRAME_SIZE = 1024
HOP_SIZE = 512
FREQS = np.array([500.0, 900.0, 1300.0, 2000.0, 3000.0, 4200.0], dtype=np.float32)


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


def decode_with_ffmpeg(ffmpeg_path: str, input_file: pathlib.Path) -> np.ndarray:
    cmd = [
        ffmpeg_path,
        "-v",
        "error",
        "-i",
        str(input_file),
        "-ac",
        "1",
        "-ar",
        str(TARGET_SR),
        "-f",
        "s16le",
        "-",
    ]
    proc = subprocess.run(cmd, capture_output=True, check=True)
    audio_i16 = np.frombuffer(proc.stdout, dtype=np.int16)
    if audio_i16.size == 0:
        raise RuntimeError(f"音频解码失败或为空: {input_file}")
    return audio_i16.astype(np.float32) / 32768.0


def goertzel_energy(frame: np.ndarray, sr: int, freq: float) -> float:
    k = int(0.5 + (len(frame) * freq) / sr)
    w = 2.0 * np.pi * k / len(frame)
    coeff = 2.0 * np.cos(w)
    s0 = 0.0
    s1 = 0.0
    s2 = 0.0
    for x in frame:
        s0 = x + coeff * s1 - s2
        s2 = s1
        s1 = s0
    power = s1 * s1 + s2 * s2 - coeff * s1 * s2
    return float(max(power, 1e-12))


def extract_features(audio: np.ndarray) -> np.ndarray:
    frames = []
    if len(audio) < FRAME_SIZE:
        return np.zeros((0, len(FREQS)), dtype=np.float32)
    for start in range(0, len(audio) - FRAME_SIZE + 1, HOP_SIZE):
        frame = audio[start : start + FRAME_SIZE]
        rms = float(np.sqrt(np.mean(frame * frame)))
        if rms < 0.01:
            continue
        energies = np.array([goertzel_energy(frame, TARGET_SR, f) for f in FREQS], dtype=np.float32)
        energies = np.log1p(energies)
        energies = energies / (np.sum(energies) + 1e-9)
        frames.append(energies)
    if not frames:
        return np.zeros((0, len(FREQS)), dtype=np.float32)
    return np.vstack(frames)


def cosine_similarity(a: np.ndarray, b: np.ndarray) -> float:
    return float(np.dot(a, b) / (np.linalg.norm(a) * np.linalg.norm(b) + 1e-9))


def select_meow_like_frames(all_features: np.ndarray) -> np.ndarray:
    # 经验分数：中频占比 + 峰值频带占比
    mid_band = all_features[:, 1] + all_features[:, 2] + all_features[:, 3]  # 900~2000Hz
    peak_band = np.max(all_features[:, 1:4], axis=1)
    score = 0.65 * mid_band + 0.35 * peak_band

    q = float(np.quantile(score, 0.70))
    selected = all_features[score >= q]
    if len(selected) < 20:
        top_idx = np.argsort(score)[-min(40, len(score)) :]
        selected = all_features[top_idx]
    return selected


def build_template_bank(selected_features: np.ndarray, k: int = 4) -> np.ndarray:
    # 归一化
    feats = selected_features.copy()
    norms = np.linalg.norm(feats, axis=1, keepdims=True) + 1e-9
    feats = feats / norms

    # 贪心选取彼此差异较大的中心，覆盖不同猫叫音色片段
    centers = [feats[np.argmax(np.max(feats, axis=1))]]
    while len(centers) < min(k, len(feats)):
        sims = np.stack([feats @ c for c in centers], axis=1)
        best = np.max(sims, axis=1)
        idx = int(np.argmin(best))
        centers.append(feats[idx])
    return np.stack(centers, axis=0)


def load_miao_feature_list(dataset_dir: pathlib.Path, meta_rel: str) -> List[np.ndarray]:
    meta = json.loads((dataset_dir / meta_rel).read_text(encoding="utf-8"))
    out: List[np.ndarray] = []
    for item in meta["files"]:
        if item.get("label", {}).get("label") != "miao":
            continue
        wav_path = dataset_dir / item["category"] / item["path"]
        if not wav_path.exists():
            continue
        x, sr = read_wav_mono_float(wav_path)
        x = resample_linear(x, sr, TARGET_SR)
        feats = extract_features(x)
        if feats.shape[0] > 0:
            out.append(feats)
            print(f"[OK] {wav_path.name}: {feats.shape[0]} frames")
    return out


def build_template(feature_arrays: List[np.ndarray]) -> tuple[np.ndarray, float]:
    if not feature_arrays:
        raise RuntimeError("没有可用的猫叫特征帧。")
    all_features = np.vstack(feature_arrays)
    if all_features.shape[0] < 4:
        raise RuntimeError(f"特征帧过少: {all_features.shape[0]}，无法建模板库。")
    selected = select_meow_like_frames(all_features)
    bank = build_template_bank(selected, k=4)

    # 阈值按“帧到最近模板”的分位数估计，更适配片段化猫叫
    sims = []
    for row in selected:
        row_n = row / (np.linalg.norm(row) + 1e-9)
        best = float(np.max(bank @ row_n))
        sims.append(best)
    sims = np.array(sims, dtype=np.float32)
    threshold = float(np.quantile(sims, 0.08))
    threshold = max(0.60, min(0.85, threshold))
    return bank, threshold


def write_header(output_file: pathlib.Path, templates: np.ndarray, threshold: float) -> None:
    dim = templates.shape[1]
    count = templates.shape[0]
    rows = []
    for i in range(count):
        row = ", ".join([f"{v:.6f}f" for v in templates[i].tolist()])
        rows.append("  {" + row + "}")
    matrix = ",\n".join(rows)
    content = f"""#pragma once

// 由 meow_template_builder.py 自动生成（Goertzel 频带 + 模板匹配）
static const int MEOW_FEATURE_DIM = {dim};
static const int MEOW_TEMPLATE_COUNT = {count};
static const float MEOW_TEMPLATES[MEOW_TEMPLATE_COUNT][MEOW_FEATURE_DIM] = {{
{matrix}
}};
static const float MEOW_THRESHOLD = {threshold:.6f}f;
"""
    output_file.write_text(content, encoding="utf-8")


def auto_discover_m4a(base_dir: pathlib.Path) -> List[pathlib.Path]:
    return sorted([p for p in base_dir.iterdir() if p.is_file() and p.suffix.lower() == ".m4a"])


def main() -> None:
    parser = argparse.ArgumentParser(description="从猫叫音频生成 ESP32 模板头文件")
    parser.add_argument("--dataset-dir", type=str, default="", help="Edge Impulse 导出目录（含 training/info.labels），仅用 label=miao 的 wav")
    parser.add_argument("--meta", type=str, default="training/info.labels", help="相对 dataset-dir 的元数据路径")
    parser.add_argument("--ffmpeg", type=str, default="", help="ffmpeg.exe 完整路径（与 --dataset-dir 二选一）")
    parser.add_argument("--output", default="meow_template.h", help="输出头文件路径")
    parser.add_argument("inputs", nargs="*", help="输入音频文件（m4a/wav 等），无 --dataset-dir 时使用")
    args = parser.parse_args()

    features: List[np.ndarray] = []

    if args.dataset_dir:
        ds = pathlib.Path(args.dataset_dir)
        features = load_miao_feature_list(ds, args.meta)
    else:
        if not args.ffmpeg:
            raise SystemExit("请指定 --dataset-dir 或 --ffmpeg")
        base = pathlib.Path(".").resolve()
        if args.inputs:
            input_files = [pathlib.Path(p) for p in args.inputs]
        else:
            input_files = auto_discover_m4a(base)

        if len(input_files) == 0:
            raise RuntimeError("未找到音频文件。请传入输入文件，或把 m4a 放在脚本同目录。")

        for f in input_files:
            audio = decode_with_ffmpeg(args.ffmpeg, f)
            feats = extract_features(audio)
            if feats.shape[0] == 0:
                print(f"[SKIP] {f.name}: 无有效帧")
                continue
            features.append(feats)
            print(f"[OK] {f.name}: {len(feats)} 帧特征")

    template_bank, threshold = build_template(features)
    out = pathlib.Path(args.output)
    write_header(out, template_bank, threshold)
    print(f"[OK] 模板已生成: {out}")
    print(f"[INFO] threshold={threshold:.4f}")


if __name__ == "__main__":
    main()
