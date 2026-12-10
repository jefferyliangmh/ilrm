#pragma once
#include <cstdint>

namespace ilrm::alarm {

// ISA-18.2 风格的报警状态机（纯逻辑，时间由调用方注入；SRS 17.2）。
// 状态集对齐 FR-ALARM-03 与概要设计 §10.2：
//   NORM / UNACK / ACKED / RTNUN / SHELVED / DSUPPR / RUNSUPP / OOS
// 其中 RUNSUPP（运行抑制）为 FR-ALARM-05 的显式扩展（设备状态抑制）。
enum class State : uint8_t {
  Normal = 0,        // 正常 NORM
  Unack = 1,         // 未确认报警（活跃）
  Acked = 2,         // 已确认报警（活跃）
  RtnUnack = 3,      // 已恢复未确认
  Shelved = 4,       // 搁置
  DSuppr = 5,        // 设计抑制
  RunSuppr = 6,      // 运行抑制（设备状态抑制）
  OutOfService = 7,  // 退出服务
};

enum class Event : uint8_t {
  Activate = 0,        // 越限进入（开延时满足）
  ReturnNormal = 1,    // 恢复（关延时满足）
  Ack = 2,             // 操作员确认
  Shelve = 3,          // 搁置
  Unshelve = 4,        // 解除搁置
  SuppressDesign = 5,  // 进入设计抑制
  UnsuppressDesign = 6,
  SuppressRun = 7,     // 进入运行抑制
  UnsuppressRun = 8,
  OutOfService = 9,    // 退出服务
  ReturnService = 10,  // 恢复服务
};

[[nodiscard]] const char* to_string(State s) noexcept;
[[nodiscard]] const char* to_string(Event e) noexcept;

// 报警记录：合成状态 + 确认锁存 + 发生标记。
// acknowledged 在搁置/抑制期间保留；occurred 表示“曾进入活跃且未闭环”，
// 二者共同决定解除搁置/抑制/退出服务时的去向。
struct Record {
  State state = State::Normal;
  bool acknowledged = false;
  bool occurred = false;
};

// 纯转移函数：输入当前记录、离散事件、底层条件当前活跃性，输出新记录。
// condition_active_now 仅在解除搁置/抑制/退出服务时用于裁决去向。
[[nodiscard]] Record step(Record cur, Event ev, bool condition_active_now) noexcept;

// 是否需要操作员确认（Unack / RtnUnack）。
[[nodiscard]] bool is_ack_required(State s) noexcept;
// 是否处于“活跃报警”显示态（Unack / Acked）。
[[nodiscard]] bool is_active_alarm(State s) noexcept;

} // namespace ilrm::alarm
