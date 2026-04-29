import argparse
import time

import serial
from serial import SerialException
import sounddevice as sd


def wait_for_binary_start(ser: serial.Serial, timeout_s: float = 8.0) -> None:
    marker = b"BEGIN_BINARY\r\n"
    buf = bytearray()
    start = time.time()
    while time.time() - start < timeout_s:
        chunk = ser.read(128)
        if not chunk:
            continue
        buf.extend(chunk)
        if len(buf) > 4096:
            del buf[:-4096]
        if marker in buf:
            return
    raise TimeoutError("未等到 BEGIN_BINARY，请检查板子程序是否正在运行。")


def open_serial_with_retry(port: str, baud: int, retries: int = 5) -> serial.Serial:
    last_err = None
    for i in range(retries):
        try:
            ser = serial.Serial(port, baudrate=baud, timeout=0.2)
            # 避免打开串口时因控制线导致异常状态
            ser.setDTR(False)
            ser.setRTS(False)
            time.sleep(0.6)
            ser.reset_input_buffer()
            return ser
        except Exception as e:
            last_err = e
            print(f"[WARN] 串口打开失败，重试 {i+1}/{retries}: {e}")
            time.sleep(0.8)
    raise RuntimeError(f"无法打开串口 {port}: {last_err}")


def main() -> None:
    parser = argparse.ArgumentParser(description="实时监听 ESP32 麦克风串口音频")
    parser.add_argument("--port", required=True, help="串口号，例如 COM5")
    parser.add_argument("--baud", type=int, default=921600, help="波特率，默认 921600")
    parser.add_argument("--sr", type=int, default=16000, help="采样率，默认 16000")
    parser.add_argument("--chunk", type=int, default=1024, help="每次播放样本数，默认 1024")
    parser.add_argument("--skip-header", action="store_true", help="跳过等待 BEGIN_BINARY，直接播放")
    args = parser.parse_args()

    bytes_per_chunk = args.chunk * 2  # int16 mono

    print(f"[INFO] 打开串口 {args.port} @ {args.baud}")
    print(f"[INFO] 播放参数: {args.sr}Hz, 16bit, mono, chunk={args.chunk}")
    print("[INFO] 按 Ctrl+C 停止")

    ser = open_serial_with_retry(args.port, args.baud)
    with ser:
        if not args.skip_header:
            wait_for_binary_start(ser)

        with sd.RawOutputStream(samplerate=args.sr, channels=1, dtype="int16", blocksize=args.chunk, latency="low") as stream:
            while True:
                try:
                    data = ser.read(bytes_per_chunk)
                    if len(data) < bytes_per_chunk:
                        continue
                    stream.write(data)
                except SerialException as e:
                    print(f"\n[WARN] 串口读取异常: {e}")
                    print("[INFO] 正在尝试恢复...")
                    time.sleep(0.5)


if __name__ == "__main__":
    main()
