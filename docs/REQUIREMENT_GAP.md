# ILRM 需求对照差距清单

对照《ILRM-SRS-001》逐模块审计当前实现，列出**伪实现**（有接口/占位但未真正工作）与**未实现**（完全缺失）。依据 SRS §6.2 模块表 + §7 功能需求 + §11 安全需求。

## 一、伪实现（占位/有接口无后端）

| # | 功能 | SRS 依据 | 现状 | 差距 |
|---|---|---|---|---|
| 1 | **报警流水线** | alarm 模块（ISA-18.2 + 越限） | 状态机/越限检测为纯逻辑（单测覆盖），但**运行时链路未接通**：样本→越限→报警事件→PostgreSQL→`/api/alarms`→前端 | 网关 `/api/alarms` 恒返回 `{"alarms":[]}`，前端报警页空 |
| 2 | **报警确认/搁置/抑制** | alarm 模块「抑制、搁置」 | 前端 `http.ts` 有 `ack`/`shelve` 方法，但网关**无** `/alarms/{id}/ack`、`/shelve` 端点 | 点击确认/搁置会 404；运行时抑制触发未实现 |
| 3 | **当日报警次数** | 实时值统计 | `/api/stats` 的 `alarmCount` 恒为 `0` | 依赖报警落库，未实现 |
| 4 | **实时帧二进制 Protobuf** | FR-RT-02 | `proto/realtime.proto` 有定义但**未生成/使用**；WebSocket 用 **JSON 文本帧** | 10k 点扩展需二进制帧，当前 JSON |
| 5 | **OPC UA 数据变更订阅** | acq-* 「订阅或轮询」 | `acq_opcua` 用**轮询**（`readValueAttribute`），非订阅 | 生产应数据变更订阅；且 OPC UA 加密策略为 `None`（SR-01 违规） |
| 6 | **冗余双活** | 冗余对「活动侧与备用侧」独立进程 | `heartbeat_monitor` 只**监控+报告角色**，备份**不真正接管 NDATA 发布** | 未实现自动故障切换的完整闭环 |
| 7 | **数据保留策略自动执行** | 保留策略 + P-10 | `downsample.ps1` 为**手动脚本**，未接入调度器；且只降采样、**未物理删除**超期原始样本 | 需 cron/Task Scheduler 自动 + 删除策略 |
| 8 | **审计持久化** | meta 模块「审计」PostgreSQL | `audit.hpp` 为**内存环形缓冲** + 文件，网关重启即丢 | 未落 PostgreSQL |
| 9 | **前端 OIDC 完整登录** | FR-SEC-02 | 审计页需**手动粘贴 token**，无登录流程/重定向/令牌刷新 | 无完整认证 UX |

## 二、未实现（完全缺失）

| # | 功能 | SRS 依据 | 说明 |
|---|---|---|---|
| 1 | **iceoryx2 本机数据面** | §6.1「协议适配器→归一化→本机数据面 iceoryx2」 | 当前用 MQTT/EMQX 代替了 iceoryx2 共享内存数据面 |
| 2 | **DBIRTH** | uns-edge「NBIRTH/DBIRTH/DATA/DEATH」 | 只实现了 NBIRTH/NDATA/NDEATH，**无设备出生证书 DBIRTH** |
| 3 | **首出（first-out）报警** | alarm「抑制、搁置、首出」 | 状态机/抑制/搁置状态有，**首出判定未实现** |
| 4 | **归一化量程/单位换算** | normalize「单位、死区、量程」 | 死区+质量映射已实现；**量程缩放/单位换算未实现** |
| 5 | **meta 模块（PostgreSQL）** | meta「资产、点表、用户、审计、报警日志」 | 资产/点表/用户/审计/报警日志均未落 PostgreSQL；点表用 `config/point_table.csv` + 硬编码 `point_unit()` |
| 6 | **SR-01 全链路加密** | 「厂级 MQTT、HTTPS、OPC UA、PostgreSQL 均加密」 | 仅 HTTPS 加密；**MQTT 走 1883 明文、OPC UA 用 None、PostgreSQL 明文** |
| 7 | **画面配置只读 API** | rt-gateway「画面配置只读 API」 | 未实现 |
| 8 | **EMQX 集群 + DB 主备** | 冗余（厂级代理、数据库） | 冗余只做了采集器心跳演示，代理集群与 QuestDB/PostgreSQL 主备未实现 |
| 9 | **Modbus RTU（串口）** | 采集（Modbus） | 只做了 Modbus TCP，未做 RTU 串口 |
| 10 | **证书到期报警运行时触发** | FR-SEC-05 | `cert_expiry` 纯逻辑 + `cert_gen` 演示有；**运行时「证书到期→报警」未接入报警流水线** |
| 11 | **报警/审计的容量计算书落地** | P-10「没有计算书不得宣称满足」 | 容量计算书在概要设计 §17 给出，但**未与 spool/QuestDB 实际字节核算对** |

## 三、已真实实现（对照 SRS 已验证）

| 模块 | 内容 | 验证 |
|---|---|---|
| acq-* | OPC UA（open62541）+ Modbus（libmodbus）客户端 → Sparkplug | QuestDB 点 1001-1003、2001-2104 落地 |
| normalize | 死区、质量映射、两套时间戳 | 单测 |
| alarm | ISA-18.2 状态机（8 态）+ 越限检测（纯逻辑） | 227 单测 |
| spool | 有界磁盘队列 + 幂等补传 | 断 QuestDB 实演补传 |
| uns-edge | Sparkplug NBIRTH/NDATA/NDEATH → EMQX | 300 点实时 |
| hist-writer | 批量 ILP 写入（非逐行 SQL）→ QuestDB | 311 点/秒 |
| rt-gateway | 快照、订阅、历史查询 API、/stats、/points 元数据、/audit | 联调验证 |
| ui | 概览/实时值/趋势/报警/审计/系统健康（+ 单位 + 统计） | 前端构建 |
| 安全 | 服务端 TLS、mTLS(nginx)、OIDC/RBAC(Keycloak)、审计、证书到期判定 | 联调验证 |
| 冗余 | 主备切换纯逻辑 + 心跳监控 | 主失联→备份晋升实演 |
| 保留 | QuestDB 三层降采样（1s→1m→1h→1d） | samples_1m 验证 |
| 浸泡 | 12h 无泄漏/时间戳单调/数据完整 | soak CSV |

## 结论

**真实实现覆盖**了数据链路主干（采集→总线→历史→网关→画面）与安全/冗余/保留的核心；**伪实现**集中在「报警运行时流水线」与「二进制帧/订阅等生产级细节」；**未实现**集中在「iceoryx2 数据面、meta(PostgreSQL) 落库、全链路加密、首出/量程」等 SRS 明确要求但当前以简化/演示方式替代的部分。这些差距需在进入生产前补齐（尤其 SR-01 加密与报警落库）。
