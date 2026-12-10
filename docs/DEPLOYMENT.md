# ILRM 部署与验收指南

本文档给出从零部署 ILRM 的步骤，以及对应 SRS 需求（FR）的验收清单。所有命令以 Windows + PowerShell 为例。

## 一、部署步骤

### 1. 环境准备
- **Docker Desktop**（跑中间件）。
- **Visual Studio 2022+**（C++23 工具链）。
- **vcpkg**（经典模式，已安装 `drogon`、`paho-mqtt`、`open62541`、`libmodbus`）。
- **Node.js + pnpm**（前端构建）。

### 2. 启动中间件（Docker）
```powershell
docker compose -f docker-compose.yml up -d questdb postgres emqx keycloak nginx
# 端口：QuestDB 9000/9009/8812、PostgreSQL 5432、EMQX 1883/18083、Keycloak 8180、nginx 9443
```

### 3. 生成证书体系 + JWKS
```powershell
.\build\gateway\ilrm_cert_gen.exe     # 生成 config/certs/{ca,server,client}.crt + .key
# 拉取 Keycloak JWKS（供网关 JWT 验证）
curl http://127.0.0.1:8180/realms/master/protocol/openid-connect/certs -o config\certs\jwks.json
```

### 4. 编译全部后台目标
```powershell
cmake -S backend -B build/gateway -G "NMake Makefiles" `
  -DCMAKE_TOOLCHAIN_FILE=<vcpkg>\scripts\buildsystems\vcpkg.cmake `
  -DVCPKG_TARGET_TRIPLET=x64-windows -DVCPKG_MANIFEST_MODE=OFF `
  -DILRM_BUILD_GATEWAY=ON -DILRM_BUILD_UNS_EDGE=ON -DILRM_BUILD_HIST_WRITER=ON `
  -DILRM_BUILD_OPCUA=ON -DILRM_BUILD_MODBUS=ON -DILRM_BUILD_TESTS=ON
cmake --build build/gateway
build\gateway\ilrm_tests.exe    # 227 项单测，应 227/0
```

### 5. 构建前端
```bash
cd frontend && pnpm install && pnpm build    # 产物 dist/ 由网关静态托管
```

### 6. 启动全链路
```powershell
.\scripts\startup.ps1 -SkipBuild             # 核心 300 点 + 网关 + 验收
# 再启动 OPC UA / Modbus（分离式）：
start "" /d build\gateway ilrm_opcua_server.exe & start "" /d build\gateway ilrm_opcua_client.exe
start "" /d build\gateway ilrm_modbus_server.exe & start "" /d build\gateway ilrm_modbus_client.exe
```

### 7. 启动浸泡测试（可选，阶段 5）
```powershell
powershell -ExecutionPolicy Bypass -File scripts\soak_test.ps1 -IntervalSec 300 -DurationMin 10080
```

## 二、验收清单（对应 SRS FR）

| # | 验收项 | 方法 | 通过标准 |
|---|---|---|---|
| 1 | 实时采集（311 点） | `curl /api/points` | `count=311` |
| 2 | 多协议采集 | QuestDB 查点 1001-1003（OPC UA）、2001-2104（Modbus） | 各点有数据 |
| 3 | 历史存储 | `curl /api/history?points=1,2,5&from=..&to=..` | rows 非空 |
| 4 | 实时推送 | WebSocket `ws://:8080/ws` | SNAPSHOT/DELTA 帧 |
| 5 | 服务端 TLS | `curl -k https://:8443/api/health` | `ok` |
| 6 | 客户端证书 mTLS | Node.js 带/不带 client.crt 访问 9443 | 无证书 400、带证书 200 |
| 7 | OIDC 认证 | `curl /api/auth`（带/不带 Bearer token） | 无 401、有 200 |
| 8 | RBAC | `curl /api/audit`（带 token） | 200（无 token 401） |
| 9 | 审计日志 | 触发查询后 `/api/audit` | 事件带单调 seq |
| 10 | 证书到期报警 | `ilrm_cert_gen.exe` 输出 | 剩余天数/级别正确 |
| 11 | 主备冗余 | 停主采集器，看 `heartbeat_monitor` | 备份晋升为主 |
| 12 | 数据保留 | `scripts/downsample.ps1` | samples_1m/1h/1d 有聚合 |
| 13 | 单位显示 | 浏览器「实时值」页 | 值旁显示单位 |
| 14 | 实时统计 | 点击点行 | 最大/最小+时刻显示 |
| 15 | 单测 | `ilrm_tests.exe` | 227/0 |

## 三、回滚与停止

```powershell
# 停止所有 ILRM 进程
Get-Process ilrm_* | Stop-Process -Force
# 停止中间件
docker compose down        # 保留数据卷；加 -v 删除数据
```
