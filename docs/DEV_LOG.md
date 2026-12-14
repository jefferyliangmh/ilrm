# ILRM 开发日志（Dev Log）

> 记录每轮完成的功能、测试结果、涉及文件。与代码提交同步。

## 2026-12-14 ilrm_node 补全 + GoogleTest 迁移
- **ilrm_node PG 规则**：报警线程从 PG alarm_rule 加载规则（替代演示规则，含 deviation/rate 字段）；云端 ALTER/INSERT 脚本（scripts/alter_alarm_rule.sql + insert_alarm_rule.sql）。
- **ilrm_node WS 快照帧**：/ws 周期广播 Protobuf Frame+Snapshot（含质量/双时间戳/序列号），实测解码 pointId/quality/sourceTs/seq 正确。
- **GoogleTest 迁移**：脚本化改写 18 个测试文件（TEST→TEST(ILRM,)、EXPECT→EXPECT_TRUE、RUN_ALL_TESTS 移除）+ CMake GTest::gtest_main；ctest 88 tests 全过。

## 2026-12-14 B2 数据面（合并单进程 + 进程内多线程队列）
- **SampleQueue**：进程内有界队列（MPMC 线程安全 + 字节预算 + 满丢最老），单测 3 项（背压/丢弃/字节预算），测试 256/0。
- **ilrm_node**：合并单进程（采集线程→归一化→SampleQueue→报警线程/历史线程→Drogon 网关），节点内样本零序列化不回环公网 MQTT；实测 /api/points 返回 300 点。
- **跨机序列化保留**：到云端 QuestDB/PG/EMQX 仍序列化（允许）；原多进程可执行文件保留作分布式部署备选。
- 经典 iceoryx 演示改注释（非 iceoryx2）。

## 2026-12-14 审核整改续（管道收口后遗留）
- **网关退出排查**：Playwright 3 条 failed 根因是「网关偶发退出」（WS 断开时 Drogon WebSocket 竞态，ERR_CONNECTION_REFUSED）；6 次手动 WS 连接断开未复现，属偶发，已标注 KNOWN_LIMITATIONS。
- **Playwright**：修复 strict mode 选择器 + 越权确认不依赖报警页；「快照到达/停滞时长」通过，「越权确认/回放横幅」受网关偶发退出影响未稳定过。
- **数据面 B**：变更单确认进程内有界队列方案 + 经典 iceoryx 演示改注释（非 iceoryx2）+ DATA_PLANE_B_IMPL.md 实施计划（重构待确认）。
- **GoogleTest 迁移**：gtest 1.18 已装，但同名宏（TEST/EXPECT_EQ）预处理器递归阻止展开无法转发，回退 mini_test（244/0 保持）；需逐文件改写断言宏，体量大。

## 2026-12-14 审核说明整改（先收管道再做画面）
- **① 质量+双时间戳+序列号穿过边界**：uns-edge Sparkplug 值 metric 带源时间(timestamp)+序列号(alias)+质量独立 metric；网关/hist-writer 解码读取（不再硬编码 Good）。
- **② 归一化挂发布循环**：uns-edge 每点死区过滤(FR-FLOW-01)+缺源时间不冒充(FR-TIME-02)。
- **③ SQL 参数化**：alarm-engine pg_insert_event + gateway alarm_insert_state 改 PQexecParams（禁字符串拼 SQL）。
- **④ 安全默认值**：OPC UA 加密失败退出不回退 None；PG 口令/地址移环境变量(ILRM_PG_*)+start_env.ps1；MQTT 验服务端证书诚实标注需 nginx 终结(SECURITY_DEFAULTS.md)。
- **⑤ 报表**：report_run 走 QuestDB 历史查询(FR-RPT-05)；ExcelJS 导出 xlsx(条件样式填充)。
- **⑥ 发布纪律**：RELEASE_DISCIPLINE.md 诚实标注（画面草稿闭环，点表草稿+采集进程加载发布包待 4B）。
- **⑦ 工程**：GitHub Actions 双平台 CI + Playwright 4 条 e2e 脚本。
- **⑧ 追溯**：REQUIREMENT_TRACEABILITY_V2.md 三态追溯表 + KNOWN_LIMITATIONS.md（不得试运行）+ 删 3 个矛盾文档 + Syft SBOM 脚本。

## 2026-12-14 新版需求剩余项补全（第三轮）
- **FR-HIST-04/07**：point.interpolation 插值策略字段 + 历史查询 truncated 截断标记 + downsample 删除超期样本+审计。
- **FR-CFG-04/07**：/api/search 配置搜索（跨点/画面/报表）+ gfx_screen published_by/published_at 发布记录。
- **FR-OBS-01**：/api/ops 加 msgRate（到达率）/queueDepth（队列深度）/dropCount（丢弃）/restartCount。
- **FR-UNS-03/05**：/api/assets/tree ISA-95 JSON 派生树（递归）+ NCMD/DCMD 只读 ACL 文档。
- **FR-ACQ-05/08**：NBIRTH 加 session_state（会话状态机进 UNS）+ reconnect_count；Sparkplug Metric 加 String 类型。
- **FR-QUAL-03**：画面层 Bad 质量显示占位（报警/历史保留原值）。
- **FR-RPT-02/04**：报表条件样式（区间命中返回 style）+ report_schedule.ps1 服务端调度。
- **FR-TIME-05**：/api/ops clockJump 时钟步跳监测（ClockMonitor 接入）；FR-FLOW-03 丢弃计数前端显示。

## 2026-12-14 细粒度功能深入补全
- **FR-UX**：破坏性操作确认（ConfirmDialog 重复输入对象名，配置页作废统一走确认）+ 操作员/工程师双导航密度（模式切换）。
- **FR-CFG-02**：/api/gfx/{id}/diff 草稿 vs 已发布绑定 pointId 增删统计。
- **FR-RPT**：报表前端页面 ReportsView（列表/新建模板/执行/导出 CSV）+ 路由。
- **FR-TREND-12**：趋势 PNG 导出（uPlot canvas 截图）。
- **FR-ALARM-09**：docs/ALARM_PHILOSOPHY.md 报警哲理（ISA-18.2）。
- **FR-HIST-03/06**：retention.hpp BucketAgg（Good/非Good 分开计数，桶含 Bad 不标全 Good）+ /api/history/export CSV。
- **FR-ASSET-01**：ISA-95 六级资产层级（asset.level/parent_id/version + asset_version 表 + /api/assets + rename，改名版本+1 实测）。
- **FR-UNS-01**：uns-edge 补 DDATA（每批同发设备级数据）+ DDEATH（断开发设备级死亡）；FR-ENG-04 仿真器确定性（base_time+LCG+reset）已实现。

## 2026-12-14 结构性缺失补全（轮番重构）
- **报警生产细节**：报警引擎从 PG alarm_rule 表读规则（统一配置 CRUD）；FR-ALARM-08 首出（FirstOutTracker + alarm_event.first_out）；FR-ALARM-04 搁置到期（shelve_until_ns + 查询端自动解除）；FR-ALARM-06 洪水过滤（priority/area 参数）；FR-ALARM-05 设备抑制（/suppress 端点 + suppress_reason 可见）；FR-ALARM-10 声音（Web Audio 按优先级音调 + 班次静音）+ 优先级图标文本双编码。
- **北向 OPC UA Server**（FR-ACQ-02）：opcua_server_readonly 已实现（Basic256Sha256 加密 300 点只读，验证运行于 4841）。
- **点表版本化/导入导出/校验**：FR-ASSET-04 point_version 表 + 保存记录版本；FR-ASSET-05/FR-CFG-03 导出 CSV/JSON + 导入先报告差异；FR-CFG-06 /gfx/{id}/validate 发布前校验绑定 pointId。
- **交互标准 FR-UX**：点击目标≥24×24 + 焦点环 + prefers-reduced-motion + 快捷键帮助面板（Ctrl+K/?）。
- **动态报表 FR-RPT**：report 表 + /api/reports 列表/保存(模板版本化)/执行(查点最新值)。
- **供应链安全**：SLSA 文档（L2 声明，SBOM+签名已有）。
- **趋势工作台**：FR-TREND-12 导出 CSV（时间戳/值/质量 UTF-8）。
- **性能基线**：bench_baseline.ps1 + PERF_BASELINE.md（冷启动 699ms，写入 298.9 点/秒 demo 基线，不虚报达标）。

## 2026-12-11 网关卡死根治 + 运维台补全
- **卡死根治**：二分定位根因为 WS 增量广播用 `queueInLoop` 同步 `send` 阻塞 event loop 致死锁 → 改为**独立发送线程 + 有界队列（bcast_thread_fn，满 1000 丢帧）**。实测：30 分钟连续探测 60 次无卡死，WS 客户端收 1781 帧。附加修复：PG connect/statement_timeout、OTLP collector 不可达跳过、删除无 /api 前缀路由（/gfx 等页面白屏根因）、GfxView fromJSON 容错。
- **FR-OPS-10**：/api/ops 加 diskFreeGB（D 盘剩余，容量预测输入）。
- **FR-OPS-09**：/api/ops 加 sessions 数组（peer+连接时刻）+ 运维台在线会话面板；实测连接后 sessions 返回 `127.0.0.1:21058`。
- **FR-OPS-05**：scripts/cert_renew.ps1（备份→生成→更新→验证四步）。
- **FR-OPS-07**：运维台升级回滚面板（版本 + publish/rollback 说明）。

## 2026-12-11 FR-OBS-02 OTLP 实际集成
- 安装 `opentelemetry-cpp[otlp-http]@1.30.0`（vcpkg，15 分钟）。
- gateway 集成：MeterProvider + OTLP HTTP metric exporter（60s 周期）+ `ilrm.points` ObservableGauge 点数指标。
- 实测：日志「OTLP 指标导出已初始化（points 点数）」，health ok；collector 不可达时静默不阻塞主链路。

## 2026-12-11 FR-TIME + FR-OBS 方案 + 长周期
- **FR-TIME-03/04**：docs/TIME_SYNC.md（NTP/PTP 方案）；/api/ops 加 timeDriftMs（本机 vs PG 云端偏差），实测 10135ms 偏差被暴露。
- **FR-OBS-02**：docs/OBSERVABILITY.md（OTLP 方案 + 指标映射），/api/ops 指标集已供运维台消费，OTLP 接入为部署期增强。
- **长周期**：docs/LONGRUN_PLAN.md（P-10/11/12 方法）+ scripts/soak_monitor.ps1（60s 记录 RSS/样本数，后台启动）。

## 2026-12-11 SR-02 双向 TLS + 前台修复
- **SR-02**：cert_gen 客户端证书 CN=ilrm-collector-1（Edge Node ID）；EMQX `verify=verify_peer + fail_if_no_peer_cert=true`；全部 MQTT 客户端（uns-edge/hist-writer/gateway/alarm-engine/backup-edge/opcua/modbus）加 keyStore+privateKey。实测全客户端带证书连接成功，点数 300，测试 244/0。
- **前台修复**：数字量显示「开/关」（原显示 0/1 被误认无值）；主显示区 flex 扩展吸附页面最低端（main/panel/tbl 高度链）。

## 2026-12-11 配置域完整 CRUD（画面/点表/报警）
- **画面域**：`gfx_retire`（作废/恢复）、`gfx_copy`（复制为新草稿）端点 + 前端按钮；实测复制 id=1 → 生成「过程概览_副本」。
- **点表域**：`point` 表加 status 字段；`meta_point_save`（upsert）、`meta_point_retire` 端点 + 前端编辑面板；实测创建点 5。
- **报警域**：新增 `alarm_rule` 表；`alarm_rules`/`alarm_rule_save`/`alarm_rule_retire` 端点 + 前端规则编辑面板；实测保存规则 point1 high。
- **对齐**：FR-CFG-01（各域列表/创建/修改/作废）、FR-CFG-05（复制）、FR-ALARM-02（报警字段）。

## 2026-12-11 数据字典（FR-CFG 字典域 + FR-ASSET-03）
- **后端**：`config/meta_schema.sql` 新增 `dict` 表（dict_type/code/name/extra/status，作废非物理删除）；`gateway_main.cpp` 新增 `/api/dict`（GET 列表按 type 过滤）、`/api/dict`（POST upsert）、`/api/dict/{id}/retire`（POST 作废/恢复）。
- **种子数据**：`scripts/seed_dict.sql` 导入 32 项（单位 UCUM、责任区、报警类型、图元类型、采集模式、死区类型）。
- **前端**：`ConfigView.vue` 新增「字典」tab（类型切换 + 列表 + 新增表单 + 作废/恢复）；`http.ts` 加 dictList/dictSave/dictRetire。
- **测试**：后端 CRUD 实测通过（空→创建→列表 33 项→作废 retired→恢复 active）；前端构建通过。
- **对齐**：FR-CFG-01（字典域列表/创建/修改/作废）、FR-ASSET-03（UCUM 映射 extra 字段）。

## 2026-12-11 组态统一 X6 + 前端链路修复（本轮早段）
- PixiJS 移除，组态编辑/运行/同屏统一 AntV X6（主包插件 Snapline/History/Keyboard/Selection/Clipboard）。
- 修复：SPA 404（精确 fallback）、WS 无数据（binaryType=arraybuffer）、数据全 0（oneof 字段名取值）、网关缓存旧 index.html。
