// Modbus RTU 采集客户端（差距⑨）：经串口（RTU 模式）读取保持寄存器/线圈并发布到厂级总线。
// 用法：modbus_rtu_client <串口> <波特率> [从站地址]
//   例：modbus_rtu_client COM1 9600 1
// 注：本机无串口硬件，无法实测 RTU 通信；代码为 libmodbus RTU 参考实现，与 TCP 版同构。
#include <MQTTClient.h>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <thread>

#include <modbus.h>

#include "ilrm/sim/points.hpp"
#include "ilrm/sparkplug/sparkplug.hpp"

using namespace ilrm;
using namespace ilrm::sparkplug;

namespace {
std::atomic<bool> g_stop{false};
const char* kGroup = "ilrm";
const char* kEdgeId = "ilrm-modbus-rtu-1";
}

int main(int argc, char** argv) {
  const char* device = (argc > 1) ? argv[1] : "COM1";
  const int baud = (argc > 2) ? std::atoi(argv[2]) : 9600;
  const int slave = (argc > 3) ? std::atoi(argv[3]) : 1;

  // RTU 模式：串口 + 9600 8N1（生产可调）
  modbus_t* ctx = modbus_new_rtu(device, baud, 'N', 8, 1);
  if (!ctx) { std::fprintf(stderr, "[modbus-rtu] 创建 RTU 上下文失败\n"); return 1; }
  modbus_set_slave(ctx, slave);
  if (modbus_connect(ctx) == -1) {
    std::fprintf(stderr, "[modbus-rtu] 串口 %s 连接失败（无串口硬件？）\n", device);
    modbus_free(ctx);
    return 1;
  }
  std::fprintf(stderr, "[modbus-rtu] 已连接串口 %s @%d 8N1，从站 %d\n", device, baud, slave);

  // MQTT（TLS，SR-01）
  MQTTClient client;
  if (MQTTClient_create(&client, "ssl://47.100.177.44:8883", kEdgeId,
                        MQTTCLIENT_PERSISTENCE_NONE, nullptr) != MQTTCLIENT_SUCCESS) {
    std::fprintf(stderr, "[modbus-rtu] MQTT create 失败\n"); return 1;
  }
  MQTTClient_connectOptions conn = MQTTClient_connectOptions_initializer;
  conn.keepAliveInterval = 20;
  MQTTClient_SSLOptions ssl = MQTTClient_SSLOptions_initializer;
  ssl.enableServerCertAuth = 1;
  ssl.trustStore = "D:/RW/ilrm/config/certs/ca.crt";
  ssl.keyStore = "D:/RW/ilrm/config/certs/client.crt";
  ssl.privateKey = "D:/RW/ilrm/config/certs/client.key";
  conn.ssl = &ssl;
  if (MQTTClient_connect(client, &conn) != MQTTCLIENT_SUCCESS) {
    std::fprintf(stderr, "[modbus-rtu] MQTT connect 失败\n"); return 2;
  }

  const std::string topic_ndata = std::string("spBv1.0/") + kGroup + "/NDATA/" + kEdgeId;
  uint64_t seq = 0;
  while (!g_stop) {
    uint16_t regs[4];
    uint8_t coils[4];
    Payload p;
    p.seq = ++seq;
    p.timestamp = static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::system_clock::now().time_since_epoch()).count());

    // 4 保持寄存器 → 点 2001-2004（×10）
    if (modbus_read_registers(ctx, 0, 4, regs) == 4) {
      for (int i = 0; i < 4; ++i)
        p.metrics.push_back(Metric::make_double(sim::point_name(2001 + i), regs[i] / 10.0));
    }
    // 4 线圈 → 点 2101-2104
    if (modbus_read_bits(ctx, 0, 4, coils) == 4) {
      for (int i = 0; i < 4; ++i)
        p.metrics.push_back(Metric::make_bool(sim::point_name(2101 + i), coils[i] != 0));
    }

    const std::string payload = p.encode();
    MQTTClient_deliveryToken dt;
    MQTTProperties props = MQTTProperties_initializer;
    MQTTClient_publish5(client, topic_ndata.c_str(), static_cast<int>(payload.size()),
                        payload.data(), 0, 0, &props, &dt);
    std::this_thread::sleep_for(std::chrono::seconds(1));
  }

  MQTTClient_disconnect(client, 1000);
  MQTTClient_destroy(&client);
  modbus_close(ctx);
  modbus_free(ctx);
  return 0;
}
