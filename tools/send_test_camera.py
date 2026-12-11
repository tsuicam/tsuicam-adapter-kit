"""tsuicam アプリの代わりに、決まった /Tsuicam/Cam を毎秒 60 回送る。ゲーム側を試すのに使う。
使い方: python send_test_camera.py [x y z yaw（度）]   （SteamVR の standing 空間、メートル）"""
import math, socket, struct, sys, time

def osc_str(s):
    b = s.encode() + b"\0"
    return b + b"\0" * (-len(b) % 4)

x, y, z, yaw = (float(v) for v in (sys.argv[1:5] if len(sys.argv) >= 5 else (0, 1.5, -1.5, 180)))
qy, qw = math.sin(math.radians(yaw) / 2), math.cos(math.radians(yaw) / 2)
sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
start = time.perf_counter()
print(f"Sending /Tsuicam/Cam ({x}, {y}, {z}) yaw {yaw} to 127.0.0.1:39570, Ctrl+C to stop")
while True:
    t_us = int((time.perf_counter() - start) * 1e6)
    msg = osc_str("/Tsuicam/Cam") + osc_str(",ffffffffh") + struct.pack(">8fq", x, y, z, 0, qy, 0, qw, 60.0, t_us)
    sock.sendto(msg, ("127.0.0.1", 39570))
    time.sleep(1 / 60)
