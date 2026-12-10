// Modbus TCP 演示服务器：4 个保持寄存器（模拟量，×10）+ 4 个线圈（数字量），供 acq_modbus 联调。
// 对应 FR-ACQ-02 / 阶段 3：modbus-demo-server → acq_modbus → EMQX → hist-writer/gateway。
#include <modbus.h>

#include <chrono>
#include <cmath>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <thread>

#ifdef _WIN32
#include <winsock2.h>
#else
#include <sys/select.h>
#endif

namespace {
volatile sig_atomic_t g_stop = 0;
void on_signal(int) { g_stop = 1; }
} // namespace

int main() {
  std::signal(SIGINT, on_signal);
#ifdef SIGTERM
  std::signal(SIGTERM, on_signal);
#endif

  modbus_t* ctx = modbus_new_tcp("127.0.0.1", 5020);
  if (!ctx) { std::fprintf(stderr, "[modbus-demo] modbus_new_tcp 失败\n"); return 1; }
  modbus_set_slave(ctx, 1);

  // 4 线圈 + 4 保持寄存器
  modbus_mapping_t* mb = modbus_mapping_new(4, 0, 4, 0);
  if (!mb) { std::fprintf(stderr, "[modbus-demo] mapping 失败\n"); modbus_free(ctx); return 2; }

  int s = modbus_tcp_listen(ctx, 1);
  if (s < 0) { std::fprintf(stderr, "[modbus-demo] listen 失败\n"); modbus_free(ctx); return 3; }
  modbus_tcp_accept(ctx, &s);
  std::fprintf(stderr, "[modbus-demo] 服务器监听 127.0.0.1:5020（4 寄存器 + 4 线圈）\n");

  uint8_t query[MODBUS_TCP_MAX_ADU_LENGTH];
  double t = 0.0;
  while (!g_stop) {
    t += 1.0;
    // 更新保持寄存器（模拟量 ×10，客户端读取后 /10 还原）
    mb->tab_registers[0] = static_cast<uint16_t>(std::llround((90.0 + 30.0 * std::sin(t / 10.0)) * 10.0));
    mb->tab_registers[1] = static_cast<uint16_t>(std::llround((50.0 + 10.0 * std::sin(t / 15.0)) * 10.0));
    mb->tab_registers[2] = static_cast<uint16_t>(std::llround((60.0 + 20.0 * std::cos(t / 12.0)) * 10.0));
    mb->tab_registers[3] = static_cast<uint16_t>(std::llround((40.0 + 5.0 * std::sin(t / 8.0)) * 10.0));
    // 更新线圈（数字量）
    mb->tab_bits[0] = static_cast<uint8_t>(std::fmod(t, 20.0) < 10.0 ? 1 : 0);
    mb->tab_bits[1] = static_cast<uint8_t>(std::fmod(t, 30.0) < 15.0 ? 1 : 0);
    mb->tab_bits[2] = static_cast<uint8_t>(std::fmod(t, 12.0) < 6.0 ? 1 : 0);
    mb->tab_bits[3] = static_cast<uint8_t>(std::fmod(t, 25.0) < 20.0 ? 1 : 0);

    // 等待请求（1s 超时，便于周期更新值）
    fd_set rfds;
    FD_ZERO(&rfds);
    const int sock = modbus_get_socket(ctx);
    FD_SET(sock, &rfds);
    struct timeval tv;
    tv.tv_sec = 1;
    tv.tv_usec = 0;
    const int sel = select(sock + 1, &rfds, nullptr, nullptr, &tv);
    if (sel > 0 && FD_ISSET(sock, &rfds)) {
      const int len = modbus_receive(ctx, query);
      if (len > 0) modbus_reply(ctx, query, len, mb);
    }
  }

  modbus_mapping_free(mb);
  modbus_close(ctx);
  modbus_free(ctx);
  return 0;
}
