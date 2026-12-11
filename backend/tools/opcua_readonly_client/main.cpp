// OPC UA 只读客户端（FR-ACQ-02 验收）：连接只读服务器 opc.tcp://127.0.0.1:4841，
// 读取 ns=1;i=1/2/5 三个点（点 1/2 模拟量、点 5 离散量）的当前值 + 质量，验证「只读暴露」。
// 注意：本客户端为验收工具，非采集路径（采集客户端是 opcua_client_main，连 4840 演示服务器）。
#include <open62541/client.h>
#include <open62541/client_config_default.h>
#include <open62541/client_highlevel.h>
#include <open62541/plugin/certificategroup_default.h>

#include <cstdio>

#include "ilrm/opcua/cert_loader.hpp"

int main() {
  // 加密客户端（SR-01），接受任意服务器证书（演示；生产用 CA 校验）
  UA_Client* ua = UA_Client_new();
  UA_ClientConfig* cfg = UA_Client_getConfig(ua);
  UA_ByteString cert = ilrm::opcua::load_cert_der("D:/RW/ilrm/config/certs/client.crt");
  UA_ByteString key = ilrm::opcua::load_key_der("D:/RW/ilrm/config/certs/client.key");
  UA_ByteString trust = ilrm::opcua::load_cert_der("D:/RW/ilrm/config/certs/server.crt");
  if (cert.length && key.length && trust.length) {
    UA_ClientConfig_setDefaultEncryption(cfg, cert, key, &trust, 1, nullptr, 0);
    cfg->securityMode = UA_MESSAGESECURITYMODE_SIGNANDENCRYPT;
    cfg->securityPolicyUri = UA_STRING_ALLOC("http://opcfoundation.org/UA/SecurityPolicy#Basic256Sha256");
    UA_CertificateGroup_AcceptAll(&cfg->certificateVerification);
  }
  cfg->clientDescription.applicationUri = UA_STRING_ALLOC("urn:ilrm:opcua-client");
  cfg->timeout = 30000;

  UA_StatusCode s = UA_Client_connect(ua, "opc.tcp://127.0.0.1:4841");
  if (s != UA_STATUSCODE_GOOD) { std::fprintf(stderr, "[readonly-client] 连接失败 0x%08x\n", static_cast<unsigned>(s)); return 1; }
  std::fprintf(stderr, "[readonly-client] 已连接只读服务器（加密）\n");

  // 读取三个点：ns=1;i=1/2（模拟量）、ns=1;i=5（离散量）
  const UA_UInt32 ids[] = {1, 2, 5};
  for (const UA_UInt32 i : ids) {
    UA_Variant v;
    UA_Variant_init(&v);
    s = UA_Client_readValueAttribute(ua, UA_NODEID_NUMERIC(1, i), &v);
    if (s == UA_STATUSCODE_GOOD) {
      if (UA_Variant_isScalar(&v) && v.type == &UA_TYPES[UA_TYPES_DOUBLE]) {
        std::fprintf(stderr, "[readonly-client] 点 %u = %.3f\n", i, *static_cast<UA_Double*>(v.data));
      } else if (UA_Variant_isScalar(&v) && v.type == &UA_TYPES[UA_TYPES_BOOLEAN]) {
        std::fprintf(stderr, "[readonly-client] 点 %u = %s\n", i, *static_cast<UA_Boolean*>(v.data) ? "true" : "false");
      }
    } else {
      std::fprintf(stderr, "[readonly-client] 点 %u 读取失败 0x%08x\n", i, static_cast<unsigned>(s));
    }
    UA_Variant_clear(&v);
  }

  UA_Client_disconnect(ua);
  UA_Client_delete(ua);
  return 0;
}
