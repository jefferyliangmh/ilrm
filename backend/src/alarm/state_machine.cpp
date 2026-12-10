#include "ilrm/alarm/state_machine.hpp"

namespace ilrm::alarm {

const char* to_string(State s) noexcept {
  switch (s) {
    case State::Normal: return "NORM";
    case State::Unack: return "UNACK";
    case State::Acked: return "ACKED";
    case State::RtnUnack: return "RTNUN";
    case State::Shelved: return "SHELVED";
    case State::DSuppr: return "DSUPPR";
    case State::RunSuppr: return "RUNSUPP";
    case State::OutOfService: return "OOS";
  }
  return "?";
}

const char* to_string(Event e) noexcept {
  switch (e) {
    case Event::Activate: return "Activate";
    case Event::ReturnNormal: return "ReturnNormal";
    case Event::Ack: return "Ack";
    case Event::Shelve: return "Shelve";
    case Event::Unshelve: return "Unshelve";
    case Event::SuppressDesign: return "SuppressDesign";
    case Event::UnsuppressDesign: return "UnsuppressDesign";
    case Event::SuppressRun: return "SuppressRun";
    case Event::UnsuppressRun: return "UnsuppressRun";
    case Event::OutOfService: return "OutOfService";
    case Event::ReturnService: return "ReturnService";
  }
  return "?";
}

// 解除搁置/抑制/退出服务后的去向：
//   条件活跃 → Unack/Acked（按确认）；条件已恢复且“曾发生未确认” → RtnUnack；
//   从未发生、或已恢复且已确认 → Normal（闭环）。
[[nodiscard]] static Record resolve(bool active, bool acked, bool occurred) noexcept {
  Record r;
  if (active) {
    r.state = acked ? State::Acked : State::Unack;
    r.acknowledged = acked;
    r.occurred = true;
  } else if (occurred && !acked) {
    r.state = State::RtnUnack;
    r.acknowledged = false;
    r.occurred = true;
  } else {
    r.state = State::Normal;
    r.acknowledged = false;
    r.occurred = false;
  }
  return r;
}

Record step(Record cur, Event ev, bool cond) noexcept {
  switch (cur.state) {
    case State::Normal:
      switch (ev) {
        case Event::Activate: cur.state = State::Unack; cur.occurred = true; break;
        case Event::SuppressDesign: cur.state = State::DSuppr; break;
        case Event::SuppressRun: cur.state = State::RunSuppr; break;
        case Event::OutOfService: cur.state = State::OutOfService; break;
        default: break; // 无效事件：保持原态（幂等 no-op）
      }
      break;

    case State::Unack:
      switch (ev) {
        case Event::Ack: cur.state = State::Acked; cur.acknowledged = true; break;
        case Event::ReturnNormal: cur.state = State::RtnUnack; break;
        case Event::Shelve: cur.state = State::Shelved; break;
        case Event::SuppressDesign: cur.state = State::DSuppr; break;
        case Event::SuppressRun: cur.state = State::RunSuppr; break;
        case Event::OutOfService: cur.state = State::OutOfService; break;
        default: break;
      }
      break;

    case State::Acked:
      switch (ev) {
        case Event::ReturnNormal: cur.state = State::Normal; cur.acknowledged = false; cur.occurred = false; break; // 已确认+恢复 → 闭环
        // 防御分支：一致检测流下 Acked 不可能收到 Activate（该转移经 Normal 再入），
        // 保留重触发语义：新事件重新要求确认。
        case Event::Activate: cur.state = State::Unack; cur.acknowledged = false; cur.occurred = true; break;
        case Event::Shelve: cur.state = State::Shelved; break;
        case Event::SuppressDesign: cur.state = State::DSuppr; break;
        case Event::SuppressRun: cur.state = State::RunSuppr; break;
        case Event::OutOfService: cur.state = State::OutOfService; break;
        default: break;
      }
      break;

    case State::RtnUnack:
      switch (ev) {
        case Event::Ack: cur = resolve(false, true, true); break; // 确认已恢复 → 闭环
        case Event::Activate: cur.state = State::Unack; cur.occurred = true; break; // 再次活跃，仍要求确认
        case Event::OutOfService: cur.state = State::OutOfService; break;
        default: break;
      }
      break;

    case State::Shelved:
      switch (ev) {
        case Event::Unshelve: cur = resolve(cond, cur.acknowledged, cur.occurred); break;
        case Event::OutOfService: cur.state = State::OutOfService; break;
        default: break;
      }
      break;

    case State::DSuppr:
      switch (ev) {
        case Event::UnsuppressDesign: cur = resolve(cond, cur.acknowledged, cur.occurred); break;
        case Event::OutOfService: cur.state = State::OutOfService; break;
        default: break;
      }
      break;

    case State::RunSuppr:
      switch (ev) {
        case Event::UnsuppressRun: cur = resolve(cond, cur.acknowledged, cur.occurred); break;
        case Event::OutOfService: cur.state = State::OutOfService; break;
        default: break;
      }
      break;

    case State::OutOfService:
      switch (ev) {
        case Event::ReturnService: cur = resolve(cond, cur.acknowledged, cur.occurred); break;
        default: break;
      }
      break;
  }
  return cur;
}

bool is_ack_required(State s) noexcept {
  return s == State::Unack || s == State::RtnUnack;
}

bool is_active_alarm(State s) noexcept {
  return s == State::Unack || s == State::Acked;
}

} // namespace ilrm::alarm
