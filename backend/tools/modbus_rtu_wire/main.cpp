// Modbus RTU 帧（PDU + CRC16）wire 客户端：手动实现 RTU 帧格式经 TCP 传输，
// 用于本机无串口硬件/虚拟串口驱动时实测 RTU 协议帧（与 modbus_new_rtu 串口模式同一 ADU 格式）。
// 用法：modbus_rtu_wire <ip> <port>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#pragma comment(lib, "ws2_32.lib")
using SockLen = int;
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
using SockLen = socklen_t;
#endif

static uint16_t crc16(const uint8_t* data, size_t len) {
  uint16_t crc = 0xFFFF;
  for (size_t i = 0; i < len; i++) {
    crc ^= data[i];
    for (int j = 0; j < 8; j++) crc = (crc & 1) ? (crc >> 1) ^ 0xA001 : (crc >> 1);
  }
  return crc;
}

static int rtu_read(int sock, uint8_t slave, uint8_t func, uint16_t addr, uint16_t qty, uint8_t* resp, int maxlen) {
  uint8_t req[8] = {slave, func, (uint8_t)(addr >> 8), (uint8_t)addr, (uint8_t)(qty >> 8), (uint8_t)qty, 0, 0};
  const uint16_t crc = crc16(req, 6);
  req[6] = (uint8_t)(crc & 0xFF);
  req[7] = (uint8_t)(crc >> 8);
  if (send(sock, reinterpret_cast<const char*>(req), 8, 0) < 0) return -1;
  const int n = recv(sock, reinterpret_cast<char*>(resp), maxlen, 0);
  if (n < 3) return -1;
  const uint16_t rcrc = crc16(resp, static_cast<size_t>(n - 2));
  if (rcrc != (uint16_t)(resp[n - 1] << 8 | resp[n - 2])) { std::fprintf(stderr, "[rtu-wire] 响应 CRC 校验失败\n"); return -1; }
  return n;
}

int main(int argc, char** argv) {
  const char* ip = (argc > 1) ? argv[1] : "127.0.0.1";
  const int port = (argc > 2) ? std::atoi(argv[2]) : 5020;

#ifdef _WIN32
  WSADATA wsa; WSAStartup(MAKEWORD(2, 2), &wsa);
#endif
  int sock = static_cast<int>(socket(AF_INET, SOCK_STREAM, 0));
  sockaddr_in sa{};
  sa.sin_family = AF_INET;
  sa.sin_port = htons(static_cast<u_short>(port));
  inet_pton(AF_INET, ip, &sa.sin_addr);
  if (connect(sock, reinterpret_cast<sockaddr*>(&sa), sizeof(sa)) != 0) {
    std::fprintf(stderr, "[rtu-wire] 连接失败\n"); return 2;
  }

  // 读 4 保持寄存器（func 3）
  uint8_t resp[260];
  int n = rtu_read(sock, 1, 3, 0, 4, resp, sizeof(resp));
  if (n > 0 && resp[1] == 3) {
    const int nb = resp[2];
    std::fprintf(stderr, "[rtu-wire] 保持寄存器(×10): ");
    for (int i = 0; i < nb / 2; i++) {
      const uint16_t v = static_cast<uint16_t>(resp[3 + i * 2] << 8 | resp[4 + i * 2]);
      std::fprintf(stderr, "%.1f%s", v / 10.0, i + 1 < nb / 2 ? " " : "\n");
    }
  } else {
    std::fprintf(stderr, "[rtu-wire] 读寄存器失败\n");
  }

  // 读 4 线圈（func 1）
  n = rtu_read(sock, 1, 1, 0, 4, resp, sizeof(resp));
  if (n > 0 && resp[1] == 1) {
    const uint8_t bits = resp[3];
    std::fprintf(stderr, "[rtu-wire] 线圈: %d %d %d %d\n", (bits >> 0) & 1, (bits >> 1) & 1, (bits >> 2) & 1, (bits >> 3) & 1);
  } else {
    std::fprintf(stderr, "[rtu-wire] 读线圈失败\n");
  }

#ifdef _WIN32
  closesocket(sock); WSACleanup();
#else
  close(sock);
#endif
  return 0;
}
