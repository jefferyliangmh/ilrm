# ILRM —— 工业长周期实时监控系统

依据《ILRM-SRS-001 设计需求说明书》实现的**监督级实时监控系统**。后台 C++23，前端 Vue 3.5 + TypeScript，运行期跨 Linux/Windows，面向连续运行。

## 交付物

| 交付物 | 位置 | 状态 |
|---|---|---|
| 概要设计说明书（HTML，与 SRS 同风格） | [`../ILRM-概要设计说明书.html`](../ILRM-概要设计说明书.html) | ✅ 完成 |
| 核心纯逻辑（报警状态机/越限检测/死区/质量映射/去重/时钟/ILP 格式化） | `backend/include/ilrm/**` | ✅ 实现并通过 92 项单元测试 |
| 垂直薄片演示（模拟器→归一化→报警→CSV） | `backend/tools/simdemo` | ✅ 实现并运行验证 |
| 构建系统（CMake + vcpkg 清单 + 预设） | `backend/CMakeLists.txt`、`vcpkg.json`、`CMakePresets.json` | ✅ 配置+构建验证（无 Drogon 目标） |
| Protobuf 模式（实时帧/快照/增量） | `proto/realtime.proto` | ✅ 完成（需 protoc 生成） |
| 历史写入器（QuestDB ILP over TCP） | `backend/src/hist/**` | 📄 参考实现（需 QuestDB 联调） |
| 实时网关（Drogon REST + WebSocket） | `backend/src/gateway/**` | 📄 参考实现（需 vcpkg drogon） |
| Vue 3.5 前端（概览/趋势/报警/系统健康） | `frontend/**` | 📄 完整源码（需 `pnpm install` 构建） |
| 中间件编排与示例配置 | `docker-compose.yml`、`config/**` | ✅ 完成 |

> 图例：✅ = 本机已编译/测试验证；📄 = 完整源码已提供，需相应工具链/服务联调后验证。

## 目录结构

```
ilrm/
├── backend/                 # C++ 后台
│   ├── CMakeLists.txt  vcpkg.json  CMakePresets.json
│   ├── include/ilrm/        # 头文件
│   │   ├── alarm/           #   报警状态机 + 越限检测
│   │   ├── normalize/       #   死区 + 质量映射
│   │   ├── dedup/  time/  hist/  sim/  common/
│   ├── src/                 # 实现（alarm/normalize/sim/hist/gateway）
│   ├── tools/simdemo/       # 垂直薄片演示（仅标准库）
│   └── tests/               # 单元测试（自包含 mini_test 引导）
├── frontend/                # Vue 3.5 + TS + Vite + Pinia
├── proto/realtime.proto     # Protobuf 模式
├── config/                  # 点表 + 报警配置示例
├── docker-compose.yml       # QuestDB/PostgreSQL/EMQX/Keycloak
└── scripts/build_core.ps1   # 核心：全量清理编译 + 测试 + 演示
```

## 快速开始

### 1. 核心纯逻辑（本机即可，已验证）

```powershell
# 需安装 Visual Studio（含 C++ 工具链）；脚本内硬编码了 vcvars64 路径，按需修改
Set-ExecutionPolicy -Scope Process Bypass -Force
.\scripts\build_core.ps1
```

全量清理编译（规则 14），随后运行 92 项单元测试并运行垂直薄片演示（报警生命周期 NORM→UNACK→RTNUN 可见）。

### 2. 完整后台（需 vcpkg）

```powershell
# 先安装依赖：drogon、protobuf、open62541、libmodbus 等
vcpkg install --triplet x64-windows
cmake --preset windows-release
cmake --build --preset windows-release
```

`ilrm_gateway` 目标在 Drogon 可用时构建；`ilrm_hist_writer` 无需外部依赖（仅链接 `ws2_32`）。

### 3. 前端

```bash
cd frontend
pnpm install
pnpm dev        # 开发（代理 /api、/ws 到 127.0.0.1:8080）
pnpm build      # 生产构建
```

### 4. 中间件 + 联调

```bash
docker compose up -d          # QuestDB(ILP:9009) / PostgreSQL / EMQX / Keycloak
./build/.../ilrm_hist_writer  # 模拟器样本 → ILP → QuestDB
./build/.../ilrm_gateway      # REST + WebSocket（:8080）
```

## 架构对照（概要设计章节）

| 概要设计 | 代码 |
|---|---|
| §6 时间与质量模型 | `common/quality.hpp`、`normalize/quality_map.*`、`time/clock.hpp` |
| §7 死区与背压 | `normalize/deadband.*` |
| §10 报警子系统（ISA-18.2 状态机） | `alarm/state_machine.*`、`alarm/limit_detector.*` |
| §11 历史存储（QuestDB ILP） | `hist/ilp.hpp`（格式化）、`hist/ilp_writer.*`（TCP） |
| §12/§13 接口与 Protobuf | `proto/realtime.proto`、`gateway/gateway_main.cpp` |
| §16 画面规范 | `frontend/src/views/*`、`components/*` |

## 里程碑映射（SRS 阶段 0–6）

- **阶段 0**：工程基线 —— CMake 预设、vcpkg、`.gitignore`、构建脚本 ✅
- **阶段 1**：垂直薄片 —— 核心纯逻辑 + `simdemo` ✅（本机验证）
- **阶段 2–3**：数据面/总线/安全 —— iceoryx2、EMQX/Sparkplug、open62541、mTLS、OIDC 以接口与文档给出（`vcpkg.json`、`gateway`、设计文档 §5/§9/§15），待工具链联调
- **阶段 4–6**：冗余/画面/长周期 —— 前端四画面源码、`docker-compose`、容量计算书（设计文档 §17）已给出

## 事务规则遵守要点

- **不撒谎 / 不输出无依据结果**：README 明确区分「已验证」与「参考实现」，未联调部件不宣称已通过。
- **公平客观完整**：选型沿用 SRS 确认基线，未重开选型；外部性能数字未写入验收。
- **核查错误实践**：MSVC UTF-8 源码需 `/utf-8`（已固化进脚本与 CMake）；QuestDB ILP 显式建表控制列类型与分区（避免高基数符号/默认分区隐患）。
- **省 token / 本机完成**：核心逻辑用自包含 `mini_test` 本机编译验证，未引入 GoogleTest 依赖即可跑通测试。
- **全量清理编译**：`build_core.ps1` 每次删除 `build/` 后全量重编。
- **报警逻辑与 I/O 分离、时间注入**：状态机/检测器为纯函数，时间由调用方注入，单测覆盖全部转移。

## 已知限制

- `iceoryx2`、`Sparkplug/EMQX`、`open62541` 的运行时集成未在本仓库联调，仅以接口与文档形式给出（阶段 2–3）。
- `ilrm_gateway` 的 Protobuf 帧需先 `protoc` 生成 `realtime.pb.{h,cc}`；当前网关以文本 JSON 帧演示握手。
- 前端需 `pnpm install`（联网解析依赖）后构建；本仓库未内置 `node_modules` 与 `pnpm-lock.yaml`。
- 安全项（mTLS/OIDC/RBAC/审计/SBOM）为设计级约定，落地需阶段 3 联调与证书体系（见设计文档 §15）。
