// OPC UA 演示服务器：暴露 3 个模拟变量（温度/压力模拟量 + 泵状态数字量），供 acq_opcua 联调。
// 对应 FR-ACQ-01（OPC UA 客户端采集）、阶段 3 联调链路：opcua-demo-server → acq_opcua → EMQX → hist-writer/gateway。
#include <open62541/server.h>
#include <open62541/server_config_default.h>

#include <chrono>
#include <cmath>
#include <cstdio>
#include <csignal>
#include <thread>

#include "ilrm/opcua/cert_loader.hpp"

namespace {
volatile sig_atomic_t g_stop = 0;
void on_signal(int) { g_stop = 1; }
} // namespace

int main() {
  std::setvbuf(stderr, nullptr, _IONBF, 0);
  std::signal(SIGINT, on_signal);
#ifdef SIGTERM
  std::signal(SIGTERM, on_signal);
#endif

  // 加密配置（SR-01：OPC UA 生产策略不得使用 None）。
  // 注意：open62541[openssl] 1.5.10 Windows 构建在 UA_ServerConfig_setDefaultWithSecurityPolicies
  // 内部崩溃（库级问题）。定义 ILRM_OPCUA_ENCRYPT 启用加密（需库修复后验证）。
  UA_Server* server = UA_Server_new();
  UA_ServerConfig* cfg = UA_Server_getConfig(server);
#ifdef ILRM_OPCUA_ENCRYPT
  UA_ByteString cert = ilrm::opcua::load_cert_der("D:/RW/ilrm/config/certs/server.crt");
  UA_ByteString key = ilrm::opcua::load_key_der("D:/RW/ilrm/config/certs/server.key");
  UA_ByteString ca = ilrm::opcua::load_cert_der("D:/RW/ilrm/config/certs/ca.crt"); // 信任 CA（客户端证书由 CA 签发）
  UA_ByteString empty = UA_BYTESTRING_NULL;
  if (cert.length == 0 || key.length == 0 ||
      UA_ServerConfig_setDefaultWithSecurityPolicies(cfg, 4840, &cert, &key,
          &ca, 1, &empty, 0, &empty, 0) != UA_STATUSCODE_GOOD) {
    std::fprintf(stderr, "[opcua-demo] 加密配置失败，回退无加密（None）\n");
    UA_ServerConfig_setDefault(cfg);
  } else {
    std::fprintf(stderr, "[opcua-demo] 加密已启用（Basic256Sha256 + SignAndEncrypt）\n");
  }
#else
  UA_ServerConfig_setDefault(cfg); // 演示默认 None（SR-01 生产禁用；加密代码见 ILRM_OPCUA_ENCRYPT）
#endif
  // 设置 ApplicationUri（与证书 SAN 的 URI 匹配，OPC UA 证书验证要求）
  cfg->applicationDescription.applicationUri = UA_STRING_ALLOC("urn:ilrm:opcua-server");

  // 3 个变量：ns=1;i=1 温度(double)、i=2 压力(double)、i=3 泵状态(bool)
  UA_NodeId ids[3];
  const char* names[3] = {"Temperature", "Pressure", "PumpRunning"};
  for (int i = 0; i < 3; i++) {
    ids[i] = UA_NODEID_NUMERIC(1, static_cast<UA_UInt32>(i + 1));
    UA_VariableAttributes attr = UA_VariableAttributes_default;
    attr.displayName = UA_LOCALIZEDTEXT(const_cast<char*>("en-US"), const_cast<char*>(names[i]));
    attr.accessLevel = UA_ACCESSLEVELMASK_READ;
    const bool is_bool = (i == 2);
    attr.dataType = UA_TYPES[is_bool ? UA_TYPES_BOOLEAN : UA_TYPES_DOUBLE].typeId;
    if (is_bool) {
      UA_Boolean b = UA_FALSE;
      UA_Variant_setScalar(&attr.value, &b, &UA_TYPES[UA_TYPES_BOOLEAN]);
    } else {
      UA_Double d = 0.0;
      UA_Variant_setScalar(&attr.value, &d, &UA_TYPES[UA_TYPES_DOUBLE]);
    }
    UA_Server_addVariableNode(server, ids[i],
        UA_NODEID_NUMERIC(0, UA_NS0ID_OBJECTSFOLDER),
        UA_NODEID_NUMERIC(0, UA_NS0ID_ORGANIZES),
        UA_QUALIFIEDNAME(1, const_cast<char*>(names[i])),
        UA_NODEID_NUMERIC(0, UA_NS0ID_BASEDATAVARIABLETYPE),
        attr, nullptr, nullptr);
  }

  // 启动网络层（监听 4840），缺此调用则客户端无法连接
  const UA_StatusCode startup = UA_Server_run_startup(server);
  if (startup != UA_STATUSCODE_GOOD)
    std::fprintf(stderr, "[opcua-demo] 启动失败 status=0x%08x\n", static_cast<unsigned>(startup));

  std::fprintf(stderr, "[opcua-demo] 服务器运行于 opc.tcp://127.0.0.1:4840\n");

  double t = 0.0;
  while (!g_stop) {
    t += 1.0;
    const double temp = 90.0 + 30.0 * std::sin(t / 10.0);
    const double pressure = 50.0 + 10.0 * std::sin(t / 15.0);
    const bool pump = (std::fmod(t, 20.0) < 10.0);

    UA_Variant v;
    UA_Variant_setScalar(&v, const_cast<double*>(&temp), &UA_TYPES[UA_TYPES_DOUBLE]);
    UA_Server_writeValue(server, ids[0], v);
    UA_Variant_setScalar(&v, const_cast<double*>(&pressure), &UA_TYPES[UA_TYPES_DOUBLE]);
    UA_Server_writeValue(server, ids[1], v);
    UA_Boolean b = pump ? UA_TRUE : UA_FALSE;
    UA_Variant_setScalar(&v, &b, &UA_TYPES[UA_TYPES_BOOLEAN]);
    UA_Server_writeValue(server, ids[2], v);

    UA_Server_run_iterate(server, true); // 处理挂起请求（非阻塞）
    std::this_thread::sleep_for(std::chrono::seconds(1));
  }

  UA_Server_run_shutdown(server);
  UA_Server_delete(server);
  return 0;
}
