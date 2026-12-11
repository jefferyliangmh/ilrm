# ILRM 可观测性方案（FR-OBS-01/02/03）

## 一、现状
- **FR-OBS-01 指标集**：已通过网关 `/api/ops` 暴露（点数/WS 客户端/报警/审计/证书/时间偏差/服务端口探测）。
- **FR-OBS-03 异步日志**：进程用 stderr 输出（无缓冲），热路径无同步刷盘。

## 二、OTLP 导出（FR-OBS-02，待接入）
- **SDK**：OpenTelemetry C++（Trace/Metric/Log 均 Stable），vcpkg 安装 `opentelemetry-cpp`。
- **导出**：OTLP/HTTP → OpenTelemetry Collector → Grafana/Tempo/Loki/VictoriaMetrics（SRS 15 周边工具）。
- **指标映射**（FR-OBS-01 各项 → OTLP Metric）：
  | 指标 | OTLP 类型 | 来源 |
  |---|---|---|
  | 到达率 | Sum/Counter | uns-edge 每会话 |
  | 队列深度 | Gauge | 各进程队列 |
  | 丢弃数 | Counter | FR-FLOW-03 |
  | 补传积压 | Gauge | spool |
  | 磁盘剩余 | Gauge | 系统 |
  | 证书到期剩余天数 | Gauge | /api/ops |
  | 时间偏差 | Gauge | FR-TIME-04 |
  | 历史写入延迟 | Histogram | hist-writer |
  | WebSocket 客户端数 | Gauge | gateway |
  | 进程重启次数 | Counter | 各进程 |

## 三、接入步骤（部署期，依赖 opentelemetry-cpp 安装）
1. vcpkg 安装 `opentelemetry-cpp`（依赖 protobuf/grpc/abseil，安装耗时约 20-30 分钟）。
2. 各 C++ 进程初始化 TracerProvider/MeterProvider/LoggerProvider，OTLP HTTP exporter 指向 collector。
3. 采集与报警进程用异步日志（FR-OBS-03 已满足，不阻塞热路径）。
4. 运维台「日志过滤/诊断包」消费已导出的日志与指标。

## 四、验收
- OTLP 导出在 R-Linux 参考环境联调（SRS 10.2）；当前 /api/ops 指标集已可供运维台消费，OTLP 接入为部署期增强。
