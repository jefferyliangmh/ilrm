# Modbus RTU 从站模拟器（RTU 帧 + CRC16 经 TCP，模拟串口网关，无需虚拟串口驱动）。
# 保持 4 个保持寄存器（×10）+ 4 个线圈，供 modbus_rtu_over_tcp_client 实测 RTU 协议。
# 用法：python modbus_rtu_slave.py [端口]
import socket
import struct
import sys

def crc16(data):
    crc = 0xFFFF
    for b in data:
        crc ^= b
        for _ in range(8):
            if crc & 1:
                crc = (crc >> 1) ^ 0xA001
            else:
                crc >>= 1
    return crc

HOLDING = [123, 456, 789, 321]   # 保持寄存器 → 客户端 ×10 后 12.3/45.6/78.9/32.1
COILS = [1, 0, 1, 0]             # 线圈 2101-2104

def read_holding(frame):
    reg = struct.unpack(">H", frame[2:4])[0]
    qty = struct.unpack(">H", frame[4:6])[0]
    data = b"".join(struct.pack(">H", HOLDING[reg + i]) for i in range(qty))
    return bytes([frame[0], 3, len(data)]) + data

def read_coils(frame):
    reg = struct.unpack(">H", frame[2:4])[0]
    qty = struct.unpack(">H", frame[4:6])[0]
    nbytes = (qty + 7) // 8
    out = bytearray(nbytes)
    for i in range(qty):
        if COILS[reg + i]:
            out[i // 8] |= 1 << (i % 8)
    return bytes([frame[0], 1, nbytes]) + bytes(out)

def respond(frame):
    func = frame[1]
    if func == 3:
        return read_holding(frame)
    if func == 1:
        return read_coils(frame)
    return None

def main():
    port = int(sys.argv[1]) if len(sys.argv) > 1 else 5020
    srv = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    srv.bind(("127.0.0.1", port))
    srv.listen(1)
    print(f"[rtu-slave] 监听 127.0.0.1:{port}（RTU over TCP）", flush=True)
    conn, addr = srv.accept()
    print(f"[rtu-slave] 客户端连接 {addr}", flush=True)
    buf = b""
    while True:
        data = conn.recv(1024)
        if not data:
            break
        buf += data
        while len(buf) >= 8:
            frame = buf[:8]
            if crc16(frame[:6]) != struct.unpack("<H", frame[6:8])[0]:
                buf = buf[1:]   # CRC 错误，跳过一字节重新对齐
                continue
            resp = respond(frame)
            if resp is not None:
                conn.sendall(resp + struct.pack("<H", crc16(resp)))
            buf = buf[8:]
    conn.close()

if __name__ == "__main__":
    main()
