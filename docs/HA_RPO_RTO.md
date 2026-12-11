# ILRM 冗余 RPO/RTO 文档（FR-HA-03 / SRS 第 19 章）

## 一、目标（SRS 19.1）
| 项 | S 级 | M 级 | 当前实现目标 |
|---|---|---|---|
| RPO（过程样本） | ≤ 5 s | ≤ 5 s | ≤ 5 s（检查点/批写间隔） |
| RTO（采集切换） | — | ≤ 5 s | ≤ 5 s（实测 3 s） |
| RTO（历史库恢复） | — | 明确 | QuestDB 双写备库即时可读 |
| RTO（事务库恢复） | — | 明确 | PG 流复制从库即时可读 |

## 二、各组件 RPO/RTO
### 1. 采集对（FR-HA-01）
- **切换**：主采集器（ilrm-collector-1）失联 → 备份（ilrm-collector-1-backup）3s 内晋升并接管发布 NBIRTH/NDATA。
- **RTO**：≤ 5 s（实测 3 s，心跳超时 3s + 即时接管）。
- **RPO**：主失联前已发布样本不丢（MQTT QoS 0 语义下，失联瞬间在途样本可能丢 1 个周期 ≈ 1 s）。
- **脑裂防护**：备份用独立 Edge Node ID，不允许双活同一 Edge ID（FR-HA-04）。

### 2. MQTT 代理（FR-HA-02）
- **三节点集群**：emqx@ilrm-emqx.local / emqx2 / emqx3。
- **单节点失效**：已连接边缘节点自动重连到存活节点；存储转发只在全部不可达时积压。
- **RTO**：客户端重连 ≈ keepAlive(20s) 检测 + 秒级重连；对采集进程而言，MQTT 断连期间由 spool 兜底。
- **RPO**：MQTT QoS 0 在代理重启瞬间的在途消息可能丢；Sparkplug 序列号 + 补传去重保证不重复。

### 3. 时序库（QuestDB，自研双写主备）
- **方案**：hist-writer 同时写主库（9009）与备库（9011），无内置复制，靠双写 + 增量同步脚本（questdb_sync.py）。
- **RPO**：主库失效时，备库最多落后「一批写入间隔」（< 5 s）。
- **RTO**：切到备库即时可读（备库常驻、持续双写）；主库恢复后 questdb_sync.py 增量补齐。
- **验证**：主备行数与 distinct ts 差异 0（此前实测 16,013,429 行一致）。

### 4. 事务库（PostgreSQL，流复制主备）
- **方案**：主库（5432，wal_level=replica）→ 从库（5433，pg_basebackup + 持续流复制）。
- **RPO**：异步流复制，从库滞后通常 < 1 s（wal_keep_size=64MB 兜底）。
- **RTO**：主库失效，从库 `pg_is_in_recovery=t`，可立即提升为读写（需 `pg_ctl promote`，秒级）。
- **验证**：从库 `pg_is_in_recovery()=t`，流复制 `started streaming WAL from primary`。

## 三、验收
- RPO/RTO 数值在 R-Linux 参考环境复测后签字（SRS 10.2）；当前为本机 Windows + 云端中间件联调值，跨公网延迟不承诺局域网指标（见 CLOUD_MIGRATION.md 提醒）。
