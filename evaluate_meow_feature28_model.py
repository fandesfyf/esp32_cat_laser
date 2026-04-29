import argparse
import pathlib

import numpy as np

from train_meow_feature28_model import load_dataset, train_lr, pick_threshold


def calc_metrics(y_true: np.ndarray, y_prob: np.ndarray, thr: float) -> dict:
    y_pred = (y_prob >= thr).astype(np.int32)
    tp = int(np.sum((y_pred == 1) & (y_true == 1)))
    tn = int(np.sum((y_pred == 0) & (y_true == 0)))
    fp = int(np.sum((y_pred == 1) & (y_true == 0)))
    fn = int(np.sum((y_pred == 0) & (y_true == 1)))

    acc = (tp + tn) / max(tp + tn + fp + fn, 1)
    pre = tp / max(tp + fp, 1)
    rec = tp / max(tp + fn, 1)
    f1 = 2 * pre * rec / max(pre + rec, 1e-9)
    return {
        "acc": acc,
        "precision": pre,
        "recall": rec,
        "f1": f1,
        "tp": tp,
        "tn": tn,
        "fp": fp,
        "fn": fn,
    }


def print_metrics(name: str, m: dict) -> None:
    print(f"[{name}] acc={m['acc']:.4f} precision={m['precision']:.4f} recall={m['recall']:.4f} f1={m['f1']:.4f}")
    print(f"[{name}] confusion: TP={m['tp']} TN={m['tn']} FP={m['fp']} FN={m['fn']}")


def main() -> None:
    parser = argparse.ArgumentParser(description="Evaluate meow feature28 model on training/testing sets")
    parser.add_argument("--dataset-dir", default="e:/singlechip/esp32/sound-recognition-on-esp32-r-export")
    args = parser.parse_args()

    ds = pathlib.Path(args.dataset_dir)
    x_train, y_train = load_dataset(ds, "training/info.labels")
    x_test, y_test = load_dataset(ds, "testing/info.labels")

    mean = x_train.mean(axis=0)
    std = x_train.std(axis=0) + 1e-6
    xtr = (x_train - mean) / std
    xte = (x_test - mean) / std

    # 训练集内部划分验证用于选阈值
    idx = np.arange(len(xtr))
    np.random.seed(42)
    np.random.shuffle(idx)
    sp = int(0.8 * len(idx))
    tr_idx, va_idx = idx[:sp], idx[sp:]

    w, b = train_lr(xtr[tr_idx], y_train[tr_idx])
    p_val = 1.0 / (1.0 + np.exp(-np.clip(xtr[va_idx] @ w + b, -20, 20)))
    thr = pick_threshold(p_val, y_train[va_idx])

    p_train = 1.0 / (1.0 + np.exp(-np.clip(xtr @ w + b, -20, 20)))
    p_test = 1.0 / (1.0 + np.exp(-np.clip(xte @ w + b, -20, 20)))

    m_train = calc_metrics(y_train, p_train, thr)
    m_test = calc_metrics(y_test, p_test, thr)

    print(f"[INFO] threshold={thr:.3f}")
    print(f"[INFO] train_samples={len(y_train)} (miao={(y_train==1).sum()} noise={(y_train==0).sum()})")
    print(f"[INFO] test_samples={len(y_test)} (miao={(y_test==1).sum()} noise={(y_test==0).sum()})")
    print_metrics("TRAIN", m_train)
    print_metrics("TEST", m_test)


if __name__ == "__main__":
    main()
