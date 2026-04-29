import argparse
import socket
import time
import wave


def main() -> None:
    parser = argparse.ArgumentParser(description="接收 ESP32 UDP 音频流（播放或保存）")
    parser.add_argument("--bind-ip", default="0.0.0.0", help="本地监听 IP，默认 0.0.0.0")
    parser.add_argument("--port", type=int, default=12345, help="本地监听端口，默认 12345")
    parser.add_argument("--sr", type=int, default=16000, help="采样率，默认 16000")
    parser.add_argument("--mode", choices=["play", "save", "both"], default="play", help="工作模式")
    parser.add_argument("--seconds", type=int, default=10, help="保存时长（秒），mode=save/both 时有效")
    parser.add_argument("--output", default="udp_mic.wav", help="保存 wav 路径，mode=save/both 时有效")
    parser.add_argument("--chunk-bytes", type=int, default=1024, help="每包字节数，默认 1024")
    args = parser.parse_args()

    play_stream = None
    if args.mode in ("play", "both"):
        import sounddevice as sd
        play_stream = sd.RawOutputStream(
            samplerate=args.sr,
            channels=1,
            dtype="int16",
            blocksize=args.chunk_bytes // 2,
            latency="low",
        )
        play_stream.start()

    target_bytes = args.seconds * args.sr * 2
    collected = bytearray()

    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    sock.bind((args.bind_ip, args.port))
    sock.settimeout(1.0)

    print(f"[INFO] listening udp {args.bind_ip}:{args.port}")
    print(f"[INFO] mode={args.mode}, sr={args.sr}, chunk_bytes={args.chunk_bytes}")
    print("[INFO] press Ctrl+C to stop")

    try:
        last_print = time.time()
        while True:
            try:
                data, addr = sock.recvfrom(4096)
            except socket.timeout:
                continue
            if not data:
                continue

            if args.mode in ("play", "both") and play_stream is not None:
                play_stream.write(data)

            if args.mode in ("save", "both"):
                remain = target_bytes - len(collected)
                if remain > 0:
                    collected.extend(data[:remain])
                    if len(collected) >= target_bytes:
                        break

            now = time.time()
            if now - last_print > 1.0:
                if args.mode in ("save", "both"):
                    progress = len(collected) / target_bytes * 100.0
                    print(f"[INFO] from {addr[0]}:{addr[1]} save_progress={progress:.1f}%")
                else:
                    print(f"[INFO] receiving from {addr[0]}:{addr[1]}")
                last_print = now
    except KeyboardInterrupt:
        print("\n[INFO] stopped by user")
    finally:
        sock.close()
        if play_stream is not None:
            play_stream.stop()
            play_stream.close()

    if args.mode in ("save", "both") and len(collected) > 0:
        with wave.open(args.output, "wb") as wf:
            wf.setnchannels(1)
            wf.setsampwidth(2)  # int16
            wf.setframerate(args.sr)
            wf.writeframes(collected)
        print(f"[OK] saved wav: {args.output} ({len(collected)} bytes)")


if __name__ == "__main__":
    main()
