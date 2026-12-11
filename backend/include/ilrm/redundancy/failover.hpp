#pragma once
// 采集器主备冗余（FR-冗余）：心跳超时判定 + 主备切换仲裁。纯逻辑，可单测；
// 心跳传输（MQTT/直连）与双实例编排在集成层。
#include <cstdint>

namespace ilrm::redundancy {

enum class Role : uint8_t { Backup = 0, Primary = 1 };

// 心跳是否超时（stale）：距上次心跳 >= timeout 即视为失联
inline bool heartbeat_stale(uint64_t last_heartbeat_ns, uint64_t now_ns, uint64_t timeout_ns) noexcept {
  return (now_ns - last_heartbeat_ns) >= timeout_ns;
}

// 主备切换（备份节点角色仲裁）：备份在「主心跳超时」时晋升为主；晋升后在「主心跳恢复」时退位为备。
// 主节点本身不跑此仲裁（主一直发布）；本函数仅用于备份节点决策「是否接管/让位」。
inline Role failover(Role current, bool primary_heartbeat_stale) noexcept {
  if (current == Role::Backup && primary_heartbeat_stale) return Role::Primary;   // 主失联 → 备份接管
  if (current == Role::Primary && !primary_heartbeat_stale) return Role::Backup;  // 主恢复 → 备份退位
  return current;
}

// 脑裂仲裁：对端不可达 → 自己为主；对端优先级更高 → 自己为备；否则维持
inline Role arbitrate(Role self, uint32_t self_priority, bool peer_alive, uint32_t peer_priority) noexcept {
  if (!peer_alive) return Role::Primary;
  if (peer_priority > self_priority) return Role::Backup;
  return self;
}

} // namespace ilrm::redundancy
