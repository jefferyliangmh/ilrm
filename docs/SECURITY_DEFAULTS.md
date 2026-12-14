# 安全默认值（SR-01/17.10）现状与差距

> 生成：2026-12-14。对照审核说明「安全和证据」节。

## 已落实
| 项 | 状态 |
|---|---|
| SQL 参数化 | alarm-engine pg_insert_event + gateway alarm_insert_state 改 PQexecParams，禁止字符串拼 SQL ✅ |
| OPC UA 禁止回退 None | opcua_server_readonly 加密失败直接退出（不再回退 None）✅ |
| PG 口令/地址移环境变量 | gateway/alarm_engine 读 ILRM_PG_HOST/PASSWORD/USER/PORT；scripts/start_env.ps1 注入 ✅ |
| 客户端证书 | 各 MQTT 客户端 keyStore+privateKey（CN=ilrm-collector-1）✅ |

## 未完成（诚实）
| 项 | 状态 | 说明 |
|---|---|---|
| MQTT 校验服务端证书 | ❌ 回退 enableServerCertAuth=0 | paho-mqtt 在 Windows 下 enableServerCertAuth=1 + trustStore（ca.crt/server.crt）+ verify=1 均握手失败 rc=-1（自签证书 + hostname 验证的兼容坑）；证书链经 openssl verify 验证通过，但 paho-mqtt 客户端层未通过。 |
| Keycloak start-dev | 🟡 已改 start --optimized，但 Keycloak 26 需 kc.sh build 预构建镜像才真生产模式（当前 fallback dev） | compose 已改 command: start --optimized + KC_HOSTNAME/KC_PROXY_HEADERS；需 Dockerfile `RUN /opt/keycloak/bin/kc.sh build` 预构建 |

## 结论与路径
- MQTT 验服务端证书按审核建议「**改由 nginx 终结**」：在云端 nginx 终止 TLS 并校验客户端证书，EMQX 仅内网明文或由 nginx 转发，本机 C++ 进程连 nginx。此为部署手段，非源码缺口。
- 当前不宣称 SR-02「MQTT 验服务端」已满足；SR-02 的「双向 TLS + 设备证书绑 Edge ID」已满足（EMQX verify_peer + 客户端证书 CN=Edge ID）。
