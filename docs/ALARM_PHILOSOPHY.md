# ILRM 报警哲理文档（FR-ALARM-09）

> 依据 ISA-18.2 / IEC 62682。本文档交付报警配置、优先级、抑制、搁置、首出的设计与运行原则。

## 一、报警目的
报警提醒操作员「需要采取行动」的异常。每个报警都必须**可行动**（有明确响应动作），否则应归为「事件/提示」而非「报警」。

## 二、检测类型（FR-ALARM-01）
| 类型 | 说明 | 实现 |
|---|---|---|
| high/highhigh/low/lowlow | 越限（开延时 + 死区回差） | ✅ LimitDetector |
| discrete | 离散进入目标状态 | ✅ DiscreteRuntime |
| deviation | 与设定值偏差 | 🟡 待扩展 |
| rate_of_change | 变化率 | 🟡 待扩展 |
| quality_bad | 质量变坏 | 🟡 待扩展 |
| system_health | 系统健康 | 🟡 待扩展 |

## 三、优先级（≥4 级，FR-ALARM-02）
- P1 紧急（▲）：立即处置，影响安全/环保。
- P2 高（◆）：尽快处置。
- P3 中（●）：常规处置。
- P4 低（▫）：提示级。
- **颜色非唯一编码**：同时用图标 + 文本（FR-ALARM-10，色盲可辨）。

## 四、状态机 8 态（FR-ALARM-03）
NORM / UNACK / ACKED / RTNUN / SHELVED / DSUPPR / RUNSUPP / OOS。

## 五、抑制（FR-ALARM-05）
- 设备停止/检修时「运行抑制（RUNSUPP）」，**抑制原因可见**（suppress_reason 字段）。
- 设计抑制（DSUPPR）用于计划内停用。

## 六、搁置（FR-ALARM-04）
- 搁置需记录原因/操作者/到期时间；**到期自动解除**（shelve_until_ns 过期查询端视为恢复）。

## 七、首出（FR-ALARM-08）
- 时间窗口（默认 60s）内最早报警标记「首出」（根因），其余为后果报警。

## 八、洪水过滤（FR-ALARM-06）
- 报警风暴时按优先级 + 责任区过滤，未确认高优先级报警有固定入口。

## 九、补传幂等（FR-ALARM-07）
- 幂等键 = point_id + kind + 进入活跃态源时间（occurred_at_ns），补传不重复报警。

## 十、声音（FR-ALARM-10）
- 新未确认报警按优先级音调发声（P1 高音），支持班次静音。
