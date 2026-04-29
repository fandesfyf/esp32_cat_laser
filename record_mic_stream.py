import argparse
import struct
import time
import wave

import serial


def wait_for_binary_start(ser: serial.Serial, timeout_s: float = 8.0) -> None:
    start = time.time()
    while time.time() - start < timeout_s:
        line = ser.readline()
        if not line:
            continue
        text = line.decode("utf-8", errors="ignore").strip()
        print(f"[ESP32] {text}")
        if text == "BEGIN_BINARY":
            return
    raise TimeoutError("未等到 BEGIN_BINARY，请检查板子是否已运行 esp32_mic_stream_test.ino")


def main() -> None:
    parser = argparse.ArgumentParser(description="接收 ESP32 串口音频流并保存为 WAV")
    parser.add_argument("--port", required=True, help="串口号，例如 COM5")
    parser.add_argument("--baud", type=int, default=921600, help="波特率，默认 921600")
    parser.add_argument("--seconds", type=int, default=10, help="录音秒数，默认 10 秒")
    parser.add_argument("--sr", type=int, default=16000, help="采样率，默认 16000")
    parser.add_argument("--output", default="mic_record.wav", help="输出 wav 文件名")
    args = parser.parse_args()

    bytes_per_sample = 2  # int16
    total_bytes = args.seconds * args.sr * bytes_per_sample
    print(f"[INFO] 目标录音: {args.seconds}s, {args.sr}Hz, 16bit, mono")
    print(f"[INFO] 目标字节数: {total_bytes}")

    with serial.Serial(args.port, args.baud, timeout=1) as ser:
        # 给板子一点时间稳定输出
        time.sleep(0.8)
        ser.reset_input_buffer()

        wait_for_binary_start(ser)

        data = bytearray()
        while len(data) < total_bytes:
            chunk = ser.read(min(4096, total_bytes - len(data)))
            if chunk:
                data.extend(chunk)
                if len(data) % (args.sr * 2) < 4096:
                    progress = len(data) / total_bytes * 100.0
                    print(f"\r[INFO] 录制进度: {progress:.1f}%", end="")

        print("\n[INFO] 录制完成，正在写入 WAV...")

    with wave.open(args.output, "wb") as wf:
        wf.setnchannels(1)
        wf.setsampwidth(2)
        wf.setframerate(args.sr)
        wf.writeframes(struct.pack(f"<{len(data)//2}h", *struct.unpack(f"<{len(data)//2}h", data)))

    print(f"[OK] 已保存: {args.output}")


if __name__ == "__main__":
    main()
