import argparse
import time
import wave

import serial


def wait_header(ser: serial.Serial, timeout_s: float = 10.0) -> None:
    start = time.time()
    while time.time() - start < timeout_s:
        line = ser.readline()
        if not line:
            continue
        text = line.decode("utf-8", errors="ignore").strip()
        if text:
            print(f"[ESP32] {text}")
        if text == "BEGIN_BINARY":
            return
    raise TimeoutError("未检测到 BEGIN_BINARY，请确认板子在运行 esp32_mic_stream_test.ino")


def save_wav(raw_pcm: bytes, output: str, sample_rate: int) -> None:
    with wave.open(output, "wb") as wf:
        wf.setnchannels(1)
        wf.setsampwidth(2)  # int16
        wf.setframerate(sample_rate)
        wf.writeframes(raw_pcm)


def main() -> None:
    parser = argparse.ArgumentParser(description="接收 esp32_mic_stream_test.ino 音频流")
    parser.add_argument("--port", required=True, help="串口号，如 COM3")
    parser.add_argument("--baud", type=int, default=921600, help="波特率，默认 921600")
    parser.add_argument("--seconds", type=int, default=10, help="录制时长（秒）")
    parser.add_argument("--sr", type=int, default=16000, help="采样率，默认 16000")
    parser.add_argument("--output", default="esp32_mic.wav", help="输出 wav 文件路径")
    args = parser.parse_args()

    total_bytes = args.seconds * args.sr * 2  # mono int16
    print(f"[INFO] 打开串口 {args.port} @ {args.baud}")
    print(f"[INFO] 录制参数: {args.seconds}s, {args.sr}Hz, 16bit, mono")

    with serial.Serial(args.port, args.baud, timeout=1) as ser:
        # 避免打开串口时重启瞬间噪声
        try:
            ser.setDTR(False)
            ser.setRTS(False)
        except Exception:
            pass
        time.sleep(0.8)
        ser.reset_input_buffer()

        wait_header(ser)

        data = bytearray()
        last_print = 0.0
        while len(data) < total_bytes:
            chunk = ser.read(min(4096, total_bytes - len(data)))
            if not chunk:
                continue
            data.extend(chunk)
            now = time.time()
            if now - last_print > 0.25:
                progress = len(data) / total_bytes * 100.0
                print(f"\r[INFO] 接收中: {progress:5.1f}%", end="")
                last_print = now

    print("\n[INFO] 接收完成，正在保存 WAV...")
    save_wav(bytes(data), args.output, args.sr)
    print(f"[OK] 已保存: {args.output}")


if __name__ == "__main__":
    main()
