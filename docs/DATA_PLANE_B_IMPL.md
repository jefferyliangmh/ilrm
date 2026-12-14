# 数据面 B 方案实施计划（进程内有界队列）

> 生成：2026-12-14。按 DATA_PLANE_DECISION.md 选 B（进程内有界队列，S 级条件备选）。

## 一、目标
- 节点内（本机 C++ 进程间）不再用公网 MQTT 冒充「节点内一跳」。
- 归一化→报警/历史打包→网关 之间走**进程内有界队列**（或单进程内队列），P-01 才有可达路径。

## 二、现状与差距
- 4 个进程（uns-edge / hist-writer / alarm-engine / gateway）各自直连公网 EMQX `ssl://47.100.177.44:8883`。
- 经典 iceoryx 演示（iceoryx_pub/sub）已改注释标注「非 iceoryx2」（见 tools/iceoryx_pub/main.cpp）。

## 三、B 方案实施步骤（需重构，体量大）
1. **合并采集/归一化/报警到单进程**（或单进程内多线程）：样本在进程内用有界队列传递，不再跨进程。
2. **网关侧**：从队列取快照/增量，跨机到云端 EMQX 仍序列化走 MQTT（跨机序列化是允许的）。
3. **删除/保留** iceoryx_pub/sub 演示（保留但标注经典 iceoryx，不再用于生产描述）。

## 四、当前状态（B2 已实现核心）
- ✅ **ilrm_node 合并单进程**（backend/src/node/node_main.cpp）：
  - 采集线程 → 归一化（死区/缺源时间）→ `SampleQueue`（进程内有界队列）
  - 报警线程（队列 pop → LimitDetector → ISA-18.2 状态机）
  - 历史线程（队列 pop → ILP 批量 → QuestDB）
  - 网关（Drogon：/api/health + /api/points 读内存快照）
  - 实测：`/api/points` 返回 300 点，节点内样本不再回环公网 MQTT。
- ✅ `SampleQueue`（backend/include/ilrm/node/sample_queue.hpp）：MPMC 线程安全 + 字节预算 + 满丢最老；单测 3 项（背压/丢弃/字节预算）。
- ✅ 经典 iceoryx 演示改注释（非 iceoryx2）。
- 🟡 **保留原多进程可执行文件**（ilrm_uns_edge/ilrm_hist_writer/ilrm_gateway/ilrm_alarm_engine）作为「分布式部署」备选，两者并存。

## 五、诚实结论
- B2 核心数据面已跑通（单进程内多线程队列，节点内零序列化不回环公网 MQTT）。
- 跨机到云端（QuestDB/PG/EMQX）仍序列化走公网（这是允许的）。
- P-01（p99≤200µs）仍需 R-Linux 参考环境实测（本机 Windows 未测）。
