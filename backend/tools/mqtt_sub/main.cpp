// 最小 MQTT 订阅器（联调验证用）：同步客户端 + MQTTClient_receive 循环。
#include <MQTTClient.h>

#include <cstdio>
#include <cstring>

int main(int argc, char** argv) {
  const char* topic = (argc > 1) ? argv[1] : "spBv1.0/ilrm/#";
  const char* host = (argc > 2) ? argv[2] : "tcp://127.0.0.1:1883";

  MQTTClient client;
  int rc = MQTTClient_create(&client, host, "ilrm-sub", MQTTCLIENT_PERSISTENCE_NONE, nullptr);
  if (rc != MQTTCLIENT_SUCCESS) { std::fprintf(stderr, "create fail rc=%d\n", rc); return 1; }

  MQTTClient_connectOptions conn = MQTTClient_connectOptions_initializer; // MQTT 3.1.1（同步客户端 receive 全支持）
  conn.cleansession = 1;
  conn.keepAliveInterval = 20;
  rc = MQTTClient_connect(client, &conn);
  if (rc != MQTTCLIENT_SUCCESS) { std::fprintf(stderr, "connect fail rc=%d\n", rc); return 2; }
  std::fprintf(stderr, "[sub] 已连接 %s，订阅 %s\n", host, topic);

  rc = MQTTClient_subscribe(client, topic, 0);
  if (rc != MQTTCLIENT_SUCCESS) { std::fprintf(stderr, "subscribe fail rc=%d\n", rc); return 3; }

  // 收 4 条消息（阻塞接收，5 秒超时）
  int count = 0;
  while (count < 4) {
    char* t = nullptr;
    int tlen = 0;
    MQTTClient_message* m = nullptr;
    rc = MQTTClient_receive(client, &t, &tlen, &m, 5000);
    if (rc == MQTTCLIENT_SUCCESS && m) {
      std::printf("[recv] %.*s (%d bytes) payload hex: ", tlen, t, m->payloadlen);
      const unsigned char* p = static_cast<const unsigned char*>(m->payload);
      const int n = m->payloadlen < 24 ? m->payloadlen : 24;
      for (int i = 0; i < n; i++) std::printf("%02x ", p[i]);
      std::printf("\n");
      MQTTClient_freeMessage(&m);
      MQTTClient_free(t);
      count++;
    } else if (rc == MQTTCLIENT_DISCONNECTED) {
      std::fprintf(stderr, "[sub] 连接断开\n");
      break;
    }
  }

  MQTTClient_disconnect(client, 1000);
  MQTTClient_destroy(&client);
  std::fprintf(stderr, "[sub] 收到 %d 条消息\n", count);
  return 0;
}
