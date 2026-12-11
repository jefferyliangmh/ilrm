# ILRM 时间同步方案（FR-TIME-03/04）

## 一、目标
- FR-TIME-03：节点受 NTP 约束；交换机支持时用 IEEE 1588-2019 / 802.1AS（PTP）。
- FR-TIME-04：暴露本机与时间源偏差估计；偏差超阈值 → 新样本时间质量降级 + 系统报警，不改写已落盘历史。

## 二、时间源与同步
| 层级 | 组件 | 同步方式 |
|---|---|---|
| 本机（采集/网关，Windows） | uns-edge/gateway/hist-writer/alarm-engine | Windows 时间服务（w32tm，NTP） |
| 云端（中间件，AlmaLinux） | QuestDB/PostgreSQL/EMQX | chrony（NTP） |

### 本机 Windows（w32tm）
```
w32tm /config /manualpeerlist:"ntp.aliyun.com ntp1.aliyun.com" /syncfromflags:manual /update
w32tm /resync
```
生产按工厂时间服务器（或 DMZ 跳板）配置 NTP 对端。

### 云端 AlmaLinux（chrony）
```
dnf install -y chrony
systemctl enable --now chronyd
# /etc/chrony.conf: server ntp.aliyun.com iburst
```

### PTP（可选，交换机支持时）
- 采集节点与交换机启用 IEEE 1588-2019（gPTP / 802.1AS），用 linuxptp。
- PTP 仅在「同机架局域网」成立；跨公网（云端）不承诺微秒级。

## 三、时间偏差监控（FR-TIME-04）
- 网关暴露 `/api/ops` 的 `timeDriftMs`：本机 UTC 与 PostgreSQL（云端）`now()` 的偏差（毫秒）。
- 阈值：偏差 > 1000 ms 时，新样本时间质量降级（时间位），并产生「系统健康」责任区报警（SR-03 责任区分开，避免与过程报警互相淹没）。
- 已落盘历史不因偏差改写（FR-TIME-04）。

## 四、验收
- 时间偏差指标在 R-Linux 参考环境复测（SRS 10.2）；跨公网仅作「粗同步」参考，不承诺 P-01/P-03 的微秒/毫秒级指标。
