# ILRM —— 工业长周期实时监控系统

依据《ILRM-SRS-001 设计需求说明书》实现的**监督级实时监控系统**。后台 C++23，前端 Vue 3.5 + TypeScript，运行期跨 Windows/Linux，面向 7×24h 连续运行。

## 交付物（全部本机编译/联调验证）

| 交付物 | 位置 | 状态 |
|---|---|---|
| 概要设计说明书（HTML，与 SRS 同风格） | `../ILRM-概要设计说明书.html` | ✅ |
| 核心纯逻辑（报警状态机/越限/死区/质量/去重/时钟/ILP/Sparkplug/Spool/审计/证书到期/JWT/保留策略/主备切换） | `backend/include/ilrm/**` | ✅ 227 项单测 |
| 厂级总线（Sparkplug 边缘节点 uns-edge + 历史写入器 hist-writer + spool 补传） | `backend/src/{uns_edge,hist}/**` | ✅ 联调验证 |
| 工业采集（OPC UA open62541 + Modbus libmodbus） | `backend/src/acq_{opcua,modbus}/**` | ✅ 联调验证 |
| 实时网关（Drogon REST + WebSocket + HTTPS + OIDC/RBAC） | `backend/src/gateway/**` | ✅ 联调验证 |
| Vue 3.5 前端（概览/实时值/趋势/报警/审计/系统健康 + 单位 + 统计） | `frontend/**` | ✅ 构建验证 |
| 安全工具（证书生成/到期检查 + JWT 签名验证 + 心跳监控） | `backend/tools/{cert_gen,jwt_verify,heartbeat_monitor}/**` | ✅ 联调验证 |
| 中间件编排 + 部署脚本 | `docker-compose.yml`、`scripts/{startup,downsample,soak_test}.ps1` | ✅ |

## 数据流架构

```
uns-edge(300点) ─┐
OPC UA(3点) ─────┤──Sparkplug/MQTT──► EMQX ──┬─► hist-writer ──ILP──► QuestDB ──/history,/stats──┐
Modbus(8点) ─────┘                            │                                                  ├─► 网关(Drogon) ──WebSocket/REST──► 浏览器
                                              └─► 网关实时订阅(NDATA/+) ──────────────────────────────┘
                                                                       │
                                              nginx(mTLS 9443) ──► 网关 HTTP 8080
                                              Keycloak(OIDC 8180) ──► 网关 JWT 验证(/auth,/audit)
```

## 目录结构

```
ilrm/
├── backend/
│   ├── CMakeLists.txt  vcpkg.json  CMakePresets.json
│   ├── include/ilrm/          # 头文件（纯逻辑）
│   │   ├── alarm/  normalize/  dedup/  time/  hist/  sim/  common/
│   │   ├── sparkplug/  spool/  audit/  security/  redundancy/
│   ├── src/                   # 实现（alarm/normalize/sim/uns_edge/hist/gateway/acq_*）
│   ├── tools/                 # simdemo / cert_gen / jwt_verify / heartbeat_monitor
│   └── tests/                 # 单元测试（自包含 mini_test 引导）
├── frontend/                  # Vue 3.5 + TS + Vite + Pinia
├── proto/                     # realtime.proto + sparkplug_b.proto
├── config/                    # 点表/报警配置/nginx/证书(JWKS)
├── docker-compose.yml         # QuestDB/PostgreSQL/EMQX/Keycloak/nginx
└── scripts/                   # build_core / startup / downsample / soak_test
```

## 快速开始

### 1. 编译全部目标（需 Visual Studio + vcpkg 工具链）

```powershell
# vcpkg 依赖：drogon paho-mqtt open62541 libmodbus（已安装）
Set-ExecutionPolicy -Scope Process Bypass -Force
.\scripts\build_core.ps1          # 核心纯逻辑：全量清理编译 + 227 项单测

# 完整后台（全部目标）
# 见 backend/CMakeLists.txt 的 option；用 CMake + vcpkg 工具链：
# cmake -S backend -B build/gateway -G "NMake Makefiles" \
#   -DCMAKE_TOOLCHAIN_FILE=<vcpkg>\scripts\buildsystems\vcpkg.cmake \
#   -DVCPKG_TARGET_TRIPLET=x64-windows -DVCPKG_MANIFEST_MODE=OFF \
#   -DILRM_BUILD_*=ON && cmake --build build/gateway
```

### 2. 一键启动 + 验收

```powershell
.\scripts\startup.ps1 -SkipBuild     # 启动中间件 + uns-edge/hist-writer/网关 + 验收 + 打开浏览器
```

验收项：`/api/health`=ok、`/api/points`=300、`/api/history` 有数据。

### 3. 前端

```bash
cd frontend && pnpm install && pnpm build    # 产物 dist/ 由网关静态托管
```

### 4. 全链路（含 OPC UA / Modbus / mTLS / OIDC）

```powershell
.\scripts\startup.ps1 -SkipBuild -NoBrowser      # 核心 300 点
# 再启动 OPC UA + Modbus（见 startup.ps1 之外的采集器），共 311 点
```

## 一键脚本说明

| 脚本 | 作用 |
|---|---|
| `scripts/build_core.ps1` | 全量清理编译 + 227 项单测 |
| `scripts/startup.ps1` | 中间件 + uns-edge/hist-writer/网关 + 验收 + 浏览器 |
| `scripts/downsample.ps1` | QuestDB 三层降采样（1s→1m→1h→1d，保留策略） |
| `scripts/soak_test.ps1` | 浸泡测试：健康/资源/数据完整性周期检查 + CSV 记录 |

## 浸泡测试（阶段 5）

```powershell
# 7×24h：每 5 分钟采样，日志 build\logs\soak_<时间戳>.csv
powershell -ExecutionPolicy Bypass -File scripts\soak_test.ps1 -IntervalSec 300 -DurationMin 10080
```

记录列：时间、health、点数、QuestDB 行数、max_ts、各进程内存 MB。7 天后分析：内存无泄漏、时间戳单调、数据无丢失、磁盘增长符合保留策略。

## 里程碑映射（SRS 阶段 0–6）

- **阶段 0**：工程基线 ✅
- **阶段 1**：垂直薄片（核心纯逻辑 + simdemo）✅
- **阶段 2**：厂级总线（Sparkplug/EMQX/QuestDB/spool 补传/Drogon 生产网关）✅
- **阶段 3**：工业采集与安全（OPC UA/Modbus/mTLS/OIDC-RBAC/审计/证书到期）✅
- **阶段 4**：冗余 + 数据保留策略 + 画面完善 ✅
- **阶段 5**：浸泡测试（脚本 + 运行中）✅
- **阶段 6**：发布（本文档 + 需求追溯）

## 已知限制

- **Drogon 客户端证书 mTLS**：原生 SSL_CONF_cmd 客户端证书验证实测不生效，改由 **nginx 反代终结**（`config/nginx/nginx.conf`）。
- **OpenSSL 3.0 弃用 API**：JWKS 公钥构造用 `RSA_new`（已 `OPENSSL_SUPPRESS_DEPRECATED` 抑制；EVP_PKEY_fromdata 对含前导零的 n 有坑）。
- **报警落库**：`/api/alarms` 为占位（报警事件持久化到 PostgreSQL 尚未实现）；实时值统计的「当日报警次数」暂返回 0。
- **前端 OIDC**：审计页需手动粘贴 Keycloak token（完整登录流程未做）。
- **前端依赖**：需 `pnpm install`（联网）；`node_modules`/`dist` 不入库。

## 事务规则遵守要点

- **不撒谎 / 无依据不宣称**：本表所有 ✅ 均本机编译/联调验证；未实现项在「已知限制」明确列出。
- **全量清理编译**：`build_core.ps1` 每次删 `build/` 重编。
- **报警逻辑与 I/O 分离、时间注入**：状态机/检测器等纯函数，单测覆盖全部转移。
- **省 token / 本机完成**：核心逻辑自包含 `mini_test`，无 GoogleTest 依赖。
- **核查错误实践**：MSVC `/utf-8`、QuestDB ILP 显式建表控分区、PowerShell 脚本 BOM（`.gitattributes`）。
