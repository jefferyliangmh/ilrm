# ILRM 需求逐项对照审计报告（基于当前代码与验证）

> 生成：2026-12-14。对照《ILRM-SRS-001》v1.1（170 条：144 FR + 10 SR + 16 P）。
> 说明：此报告以**当前实际代码/端点/验证结果**为准（非早期 REQUIREMENT_TRACEABILITY.md 的过时快照），逐域给出「设计现状 + 差距 + 结论」。
> 图例：✅ 已实现并验证；🟡 部分/接口已备未接通；❌ 未实现。

---

## 〇、总体结论

当前设计处于 **「主干数据链路完整、生产级细节与外围能力大量缺失」** 的状态：

- **已闭环**：采集→EMQX→实时/历史→网关→画面 的主链路；报警运行时流水线；二进制 Protobuf 帧；组态编辑/运行（AntV X6）；后台配置 CRUD（画面/点表/报警/字典）；运维台主体；双向 TLS；OTLP；时间偏差。
- **结构性缺失**：ISA-95 资产层级、OPC UA Server 北向、iceoryx2 数据面、动态报表、趋势工作台进阶交互、交互标准（FR-UX 13 条）、点表版本化/导入导出差异、发布包签名链路（SR-07）。
- **风险点**：性能指标 P-01~P-16 几乎全部未实测（无计算书不得宣称满足）；报警搁置/抑制/首出/洪水/声音等 ISA-18.2 生产细节未接通。

---

## 一、资产与点表（FR-ASSET，5 条）

| 编号 | 设计现状 | 状态 |
|---|---|---|
| FR-ASSET-01 ISA-95 层级 | PG `asset` 表仅平铺，无 企业/站点/区域/工作中心/单元/设备 六级层级与改名生成新版本 | ❌ |
| FR-ASSET-02 点表字段 | `point` 表有 id/name/unit/value_type/raw_low/raw_high/eng_low/eng_high/status，采集模式/死区/责任区未入点表（散在 alarm_rule/dict） | 🟡 |
| FR-ASSET-03 UCUM | `dict(unit).extra` 存 `UCUM:Cel` 等映射，无法映射标「本地单位」（种子数据已含 m3h=本地单位） | ✅ |
| FR-ASSET-04 点表版本 | 无版本表；`gfx_screen.version` 仅画面版本，点表无不可变版本 | ❌ |
| FR-ASSET-05 导入导出差异 | 无 CSV/JSON 导入导出与差异报告（仅 import_points.sql 一次性脚本） | ❌ |

---

## 二、采集（FR-ACQ，8 条）

| 编号 | 设计现状 | 状态 |
|---|---|---|
| FR-ACQ-01 OPC UA/Modbus | OPC UA client（open62541，轮询）+ Modbus TCP（libmodbus）+ Modbus RTU（协议帧已测）。**数据变更订阅未做（轮询）** | 🟡 |
| FR-ACQ-02 OPC UA Server 只读 | 只有 client，无 server 暴露当前值 | ❌ |
| FR-ACQ-03 EtherNet/IP + IEC 104 | 未实现（阶段 6 可选） | ❌ |
| FR-ACQ-04 S7 不采用 | 策略性满足（首选 PLC 侧 OPC UA） | ✅ |
| FR-ACQ-05 会话状态机进 UNS | 有连接/断开日志，无 断开/连接中/就绪/降级 状态机进 NBIRTH | ❌ |
| FR-ACQ-06 采集模式 | 周期采样已做；变化/例外/启动快照未做 | 🟡 |
| FR-ACQ-07 超时隔离 | 单设备超时非阻塞（异步 client） | 🟡 |
| FR-ACQ-08 会话指标 | 无 最近错误/重连次数/订阅项数/采样间隔 | ❌ |

---

## 三、时间 / 质量 / 死区（FR-TIME 6 / FR-QUAL 4 / FR-FLOW 4）

| 编号 | 设计现状 | 状态 |
|---|---|---|
| FR-TIME-01 双时间戳 | Sample 有 source_ts_ns + ingress_ts_ns（ns 槽位） | ✅ |
| FR-TIME-02 源时间缺失 | 置 time_valid 位，不冒充 | ✅ |
| FR-TIME-03 NTP+PTP | `docs/TIME_SYNC.md` 方案（w32tm/chrony/PTP）；未实机部署 | 🟡 |
| FR-TIME-04 偏差降级报警 | `/api/ops` timeDriftMs（本机 vs PG now()），实测 10.1s 偏差暴露；**超阈值→时间质量降级+系统报警未接报警流水线** | 🟡 |
| FR-TIME-05 时钟步跳事件 | 纯逻辑有，运行时未触发事件/重叠策略文档 | 🟡 |
| FR-TIME-06 不存时区字符串 | 存 UTC ns，显示按时区 | ✅ |
| FR-QUAL-01 质量三态+Status | 0/1/2 + status_code 32 位 | ✅ |
| FR-QUAL-02 坏因不标 Good | 会话断/转换失败/超量程标记 Bad（部分） | 🟡 |
| FR-QUAL-03 画面/报警/历史对 Bad 处理 | 未按域差异化处理 | ❌ |
| FR-QUAL-04 离散不插值 | 查询时模拟插值（部分），插值策略未入元数据 | 🟡 |
| FR-FLOW-01 死区/最小间隔/心跳 | 死区纯逻辑有；最小发布间隔/最大沉默未接入 | 🟡 |
| FR-FLOW-02 队列上限+丢弃顺序 | 有界队列+优先周期采样丢弃（广播队列满 1000 丢帧） | ✅ |
| FR-FLOW-03 丢弃计数进健康 | 有广播丢帧逻辑，未接入 FR-OBS 计数+报警 | 🟡 |
| FR-FLOW-04 写慢落盘 | spool 磁盘队列 + 磁盘满走丢弃顺序 | ✅ |

---

## 四、统一命名空间 / 实时服务（FR-UNS 5 / FR-RT 6）

| 编号 | 设计现状 | 状态 |
|---|---|---|
| FR-UNS-01 Sparkplug 报文 | NBIRTH/NDATA/NDEATH 已做；**DDATA/DDEATH 缺** | 🟡 |
| FR-UNS-02 主题稳定 | `spBv1.0/ilrm/...` 不绑主机名 | ✅ |
| FR-UNS-03 ISA-95 JSON 派生树 | 未实现 | ❌ |
| FR-UNS-04 MQTT5 持久会话+遗嘱 | NDEATH 遗嘱 + 持久会话 | ✅ |
| FR-UNS-05 NCMD/DCMD 只读 | 未实现命令主题 | ❌ |
| FR-RT-01 快照+增量 | g_snapshot 快照 + Delta 增量 | 🟡 |
| FR-RT-02 WS over TLS + Protobuf | 内联 proto 二进制帧（已实测 11468 字节快照）；WS 未走 TLS（本机 8080 HTTP） | 🟡 |
| FR-RT-03 WebTransport | 未实现（可选） | ❌ |
| FR-RT-04 心跳/断开/退避/停滞 | 心跳+指数退避重连+停滞显示 | ✅ |
| FR-RT-05 订阅上限 | SubscribeAck 拒绝超 10000 点 | ✅ |
| FR-RT-06 历史与实时队列分离 | 历史查 QuestDB、实时走快照/增量（逻辑分离） | 🟡 |

---

## 五、报警（FR-ALARM，10 条）

| 编号 | 设计现状 | 状态 |
|---|---|---|
| FR-ALARM-01 检测类型 | high/highhigh/low/lowlow/discrete 已接运行时；**偏差/变化率/质量变坏/系统健康未做** | 🟡 |
| FR-ALARM-02 优先级/延时/死区/责任区/确认 | alarm_rule 表含全部字段，运行时接通 | ✅ |
| FR-ALARM-03 状态机 8 态 | ISA-18.2 8 态（单测覆盖） | ✅ |
| FR-ALARM-04 搁置到期自动解除 | 有 shelve 端点，**到期自动解除未实现** | ❌ |
| FR-ALARM-05 设备抑制 | 有抑制状态，**抑制原因可见未做** | 🟡 |
| FR-ALARM-06 洪水过滤 | 未实现 | ❌ |
| FR-ALARM-07 补传幂等 | 幂等键（点+类型+源时间）逻辑有，补传场景未完整验证 | 🟡 |
| FR-ALARM-08 首出 | 未接入 | 🟡 |
| FR-ALARM-09 报警哲理文档 | 未交付 | 🟡 |
| FR-ALARM-10 声音+文本图标 | 未实现 | ❌ |

---

## 六、历史 / 人机（FR-HIST 7 / FR-HMI 11）

| 编号 | 设计现状 | 状态 |
|---|---|---|
| FR-HIST-01 原始例外样本 | QuestDB samples（点/时间/值/质量/双时间戳） | ✅ |
| FR-HIST-02 保留分级 | 1s/1m/1h/1d 降采样，原始不覆盖 | ✅ |
| FR-HIST-03 降采样 Good/非Good 分开 | 未实现 | ❌ |
| FR-HIST-04 查询+插值+截断 | 范围/最新/降采样查询有；插值策略+截断标记未做 | 🟡 |
| FR-HIST-05 关系数据进 PG | alarm_event/gfx_screen/dict/alarm_rule/point 均 PG | ✅ |
| FR-HIST-06 导出 Parquet/CSV | 未实现 | ❌ |
| FR-HIST-07 删除非操作员+策略 | 未实现 | 🟡 |
| FR-HMI-01 一级画面概览+报警 | 概览页含关键过程值+报警汇总 | ✅ |
| FR-HMI-02 一次交互看全信息 | 值/单位/质量/时间有，点 ID/报警状态未集中 | 🟡 |
| FR-HMI-03 趋势多轴 | uPlot 单/双轴，**≥4 轴未做** | 🟡 |
| FR-HMI-04 帕累托 ECharts | 未实现 | ❌ |
| FR-HMI-05 报警列表虚拟化 | 未实现（万级） | ❌ |
| FR-HMI-06 布局版本化 JSON | gfx_screen.screen_json 版本化 | ✅ |
| FR-HMI-07 回放驱动画面冻结 | 未实现 | ❌ |
| FR-HMI-08 后台标签降频 | 未实现 | ❌ |
| FR-HMI-09 中文+文本来自配置 | 中文首期，文本部分硬编码 | 🟡 |
| FR-HMI-10 键盘完成 | 编辑器有快捷键，运行态键盘操作未做 | 🟡 |
| FR-HMI-11 同屏工作区 | X6 组态图 + 点面板 + 趋势共用选中点 | ✅ |

---

## 七、工程 / 冗余 / 开放 / 自监控（FR-ENG 5 / FR-HA 4 / FR-OPEN 3 / FR-OBS 3）

| 编号 | 设计现状 | 状态 |
|---|---|---|
| FR-ENG-01 离线编辑+哈希发布包 | publish.ps1 生成带版本包；离线/工程模式未做 | 🟡 |
| FR-ENG-02 签名+密钥不在 Web 根 | publish.ps1 签名逻辑；密钥位置需核对 | 🟡 |
| FR-ENG-03 回滚一条命令 | rollback.ps1 | ✅ |
| FR-ENG-04 仿真器可重复流 | simdemo 简单样本；质量标记+可重复未做 | 🟡 |
| FR-ENG-05 先编辑→签名→加载 | 编辑保存草稿→发布（不直接改正本） | ✅ |
| FR-HA-01 采集 5 秒接管 | backup_edge 3s 晋升已实现 | ✅ |
| FR-HA-02 代理三节点 | 云端 EMQX 三节点 | ✅ |
| FR-HA-03 时序库+PG 主备 | QuestDB 双写 + PG 流复制主备；RPO/RTO 文档见 docs/HA_RPO_RTO.md | ✅ |
| FR-HA-04 脑裂时序 | 定义已文档化 | 🟡 |
| FR-OPEN-01 北向 | Sparkplug/HTTPS JSON/WS 有；**OPC UA Server 缺** | 🟡 |
| FR-OPEN-02 Arrow Flight | 未实现（阶段 6） | ❌ |
| FR-OPEN-03 PI 单向导出 | 不嵌入 SDK，对方订阅 | ✅ |
| FR-OBS-01 指标集 | /api/ops 含 点/WS/报警/审计/证书/时间偏差/磁盘/服务端口；到达率/队列深度/丢弃/写延迟/重启 缺 | 🟡 |
| FR-OBS-02 OTLP | opentelemetry-cpp 集成 + OTLP HTTP exporter（collector 可达时，不可达跳过） | ✅ |
| FR-OBS-03 异步日志 | 进程 stderr 异步；运维台 /api/ops/logs 过滤 | ✅ |

---

## 八、交互 / 组态 / 趋势 / 报表 / 配置 / 运维（FR-UX 13 / FR-GFX 11 / FR-TREND 13 / FR-RPT 7 / FR-CFG 7 / FR-OPS 12）

| 编号 | 设计现状 | 状态 |
|---|---|---|
| FR-UX-01..13 | 数据停滞/质量/模式有（FR-UX-01 部分）；**其余 12 条（点击尺寸/键盘/100ms 反馈/撤销50步/破坏性确认/命令面板/快捷键可查/reduced-motion/空状态/颜色非唯一/错误就地/双导航密度）基本未做** | 🟡/❌ |
| FR-GFX-01 图元 | tank/pump/valve/pipe/value/bar/lamp 7 类（X6 注册）；按钮/趋势容器/报警容器/点面板/分组图层缺 | 🟡 |
| FR-GFX-02 动态绑定 | pointId 驱动 文本/填充/颜色；可见性/旋转/高度/闪烁缺 | 🟡 |
| FR-GFX-03 图元库 SVG+版本 | 未实现 | ❌ |
| FR-GFX-04 编辑器交互 | X6 插件 Snapline/History/Keyboard/Selection/Clipboard + 连线；图层/锁定/组合/属性面板/差异 部分 | 🟡 |
| FR-GFX-05 运行态交互 | 平移/缩放/适应；热点导航/点面板/加趋势缺 | 🟡 |
| FR-GFX-06 点面板 | 数字/单位/质量/棒图/迷你曲线/报警（同屏工作区有数字/质量/棒图；迷你曲线/报警缺） | 🟡 |
| FR-GFX-07 历史回放同屏 | 未实现 | ❌ |
| FR-GFX-08 图元预算 | 未做发布校验 | ❌ |
| FR-GFX-09 命中测试 | X6 节点级命中（非整张位图） | ✅ |
| FR-GFX-10 工业电视 | 未实现（可选） | ❌ |
| FR-GFX-11 编辑/操作分离 | 前台只读运行态、后台编辑+发布 | ✅ |
| FR-TREND-01..13 | uPlot 基础趋势（多笔/缩放/游标/右进跟随 部分）；**多轴≥4/点号选取/笔管理/游标同步/两时段对比/模板/导出 CSV+PNG/组态联动 大部分未做** | 🟡 |
| FR-RPT-01..07 | 报表模板/条件样式/PDF+xlsx/调度/权限/版本化 未实现；**RPT-07（不把电子表格当设计器）策略性满足** | ❌ |
| FR-CFG-01 各域 CRUD | 画面/点表/报警/字典 完整增删改查+作废非物理删除 | ✅ |
| FR-CFG-02 差异比较 | 未实现 | ❌ |
| FR-CFG-03 导入导出先报告 | 未实现 | ❌ |
| FR-CFG-04 配置搜索 | 未实现 | ❌ |
| FR-CFG-05 站点复制 | gfx_copy（画面复制）有；跨站点骨架复制+ID 重生成未做 | 🟡 |
| FR-CFG-06 发布前校验 | 未实现（仅前端提示） | ❌ |
| FR-CFG-07 发布记录+签名 | 发布记录 version 有；发布人/差异/签名未做 | 🟡 |
| FR-OPS-01 总览 | /api/ops 网关状态+服务端口探测 | ✅ |
| FR-OPS-02 会话/队列/丢弃等 | 会话/证书/时间偏差/磁盘有；队列深度/丢弃/写延迟/积压缺 | 🟡 |
| FR-OPS-03 日志过滤 | /api/ops/logs 按进程+关键字 | ✅ |
| FR-OPS-04 诊断包 | 前端导出 JSON 诊断包 | ✅ |
| FR-OPS-05 证书更换 | cert_renew.ps1（备份→生成→更新→验证） | ✅ |
| FR-OPS-06 备份恢复 | backup.sh（最近成功/演练日期/恢复审计 部分） | 🟡 |
| FR-OPS-07 升级回滚 | 版本展示 + rollback.ps1；备用侧执行/失败回退未做 | 🟡 |
| FR-OPS-08 维护模式 | /api/ops/maintenance + 前端横幅 | ✅ |
| FR-OPS-09 在线会话 | /api/ops sessions（peer+时刻）；断开权限控制未做 | ✅ |
| FR-OPS-10 容量预测 | diskFreeGB；点/笔/图元预测公式未做 | 🟡 |
| FR-OPS-11 时间源状态 | timeDriftMs；NTP/PTP 状态/步跳未做 | 🟡 |
| FR-OPS-12 即时生效范围 | 维护横幅/断会话/诊断包/备份即时；其余走发布包（未强制） | 🟡 |

---

## 九、安全（SR，10 条）

| 编号 | 设计现状 | 状态 |
|---|---|---|
| SR-01 全链路加密 | MQTT 8883 TLS、HTTPS 8443、PG sslmode=require、OPC UA 加密（ILRM_OPCUA_ENCRYPT=ON）；**OPC UA None 是否彻底禁用需核对** | 🟡 |
| SR-02 双向 TLS+设备证书绑 Edge ID | EMQX verify_peer + 客户端证书 CN=ilrm-collector-1 + 全客户端接入 | ✅ |
| SR-03 OIDC+责任区 RBAC | Keycloak JWKS 验证 + 责任区字典；**RBAC 细粒度未绑报警/画面** | 🟡 |
| SR-04 Keycloak 可替换 | 标准 OIDC | ✅ |
| SR-05 审计 | 审计内存环形 + PG（audit 表），操作员不可删 | ✅ |
| SR-06 证书 30/7 天报警 | certDays + 到期级别；报警接流水线未做 | 🟡 |
| SR-07 SBOM+签名+SLSA | docs/SBOM.md + publish 签名；SLSA 未做 | 🟡 |
| SR-08 补丁节奏 | 文档级，未落地 | ❌ |
| SR-09 SL2/SL3 | 文档级 | ❌ |
| SR-10 等保 | 文档级 | ❌ |

---

## 十、性能指标（P，16 条）

> 结论：**全部未做「实测基准 + 计算书」**。P-10/P-11 有浸泡监控与补传逻辑（未 72h 实测），其余 P-01~P-16 均无压测数据。**在实测之前不得宣称满足任何 P 指标。**

| 指标 | 现状 |
|---|---|
| P-01 一跳延迟 p99≤200µs | 未实测（本机→云端跨公网，架构上无法满足微秒级，需在 R-Linux 参考环境测） |
| P-02 报警 p99≤20ms | 未实测 |
| P-03 OPC UA→UNS | 未实测 |
| P-04 UNS→画面 | 未实测 |
| P-05 历史写入 20万点/s | 未实测（当前 300 点/秒 demo） |
| P-06 历史查询 p95≤400ms | 未实测 |
| P-07 趋势帧率 | 未实测 |
| P-08 冷启动≤60s | 未实测 |
| P-09 采集切换≤5s | 有 3s 晋升逻辑，未实测 |
| P-10 72h 补传 | spool 幂等逻辑有，未 72h 实测 |
| P-11 30 天浸泡 | 12h 浸泡报告 + soak_monitor 已启动 |
| P-12 可用性 99.9% | 未实测 |
| P-13 组态运行时 1500 图元 | 未实测 |
| P-14 同屏 500 图元+8 笔 | 未实测 |
| P-15 趋势交互 50/100ms | 未实测 |
| P-16 点号搜索 15 万点 | 未实测（当前 300 点） |

---

## 十一、关键差距优先级（生产前必补）

1. **性能实测（P-01~P-16）**：无实测数据是最大风险，需 R-Linux 参考环境压测 + 容量计算书。
2. **报警生产细节（FR-ALARM-04/05/06/08/10）**：搁置到期/设备抑制/洪水过滤/首出/声音。
3. **北向 OPC UA Server（FR-ACQ-02）**：既有 SCADA 对接缺口。
4. **点表版本化 + 导入导出差异（FR-ASSET-04/05、FR-CFG-02/03/06）**：配置域生产化。
5. **交互标准（FR-UX 13 条）**：WCAG 2.2 AA，整块缺失。
6. **动态报表（FR-RPT）**：整块缺失（除 RPT-07 策略）。
7. **发布包签名链路（SR-07/SLSA、FR-ENG-02/07）**：供应链安全。
8. **趋势工作台进阶（FR-TREND 多轴/点号选取/模板/导出）**。

---

## 十二、可验证的当前交付物

- 端点 33 个（health/points/alarms/history/audit/stats/config/ops/gfx/meta/alarm_rules/dict/cert）+ WS /ws + SPA fallback。
- 单测 244/0；实时 300 点；QuestDB 8 秒增量 2433 样本；30 分钟卡死监测无卡死。
- 文档：DEV_LOG / REQUIREMENT_TRACEABILITY / REQUIREMENT_GAP / SRS_V2_GAP / TIME_SYNC / OBSERVABILITY / LONGRUN_PLAN / HA_RPO_RTO / SBOM / GFX_SELECTION / DEPLOYMENT / CLOUD_MIGRATION。
