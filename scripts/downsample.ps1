# 数据保留策略降采样任务（阶段4）：按保留策略把原始样本聚合到 samples_1m（1min）/ samples_1h（1h）/ samples_1d（1d）。
# 用法：.\scripts\downsample.ps1 [-RawDays 7 -MinuteDays 30 -HourDays 365]
# 生产由调度器（cron/Task Scheduler）周期执行；策略参数对应 ilrm::hist::RetentionPolicy。
param([int]$RawDays = 7, [int]$MinuteDays = 30, [int]$HourDays = 365)

function Exec-Q($sql) {
  curl.exe -sS --max-time 60 --get --data-urlencode "query=$sql" "http://47.100.177.44:9000/exec" 2>$null
}

# 1. 建降采样表（幂等）
Exec-Q "CREATE TABLE IF NOT EXISTS samples_1m (ts TIMESTAMP, point_id LONG, avg_v DOUBLE, max_v DOUBLE, min_v DOUBLE, cnt LONG) timestamp(ts) PARTITION BY DAY" | Out-Null
Exec-Q "CREATE TABLE IF NOT EXISTS samples_1h (ts TIMESTAMP, point_id LONG, avg_v DOUBLE, max_v DOUBLE, min_v DOUBLE, cnt LONG) timestamp(ts) PARTITION BY DAY" | Out-Null
Exec-Q "CREATE TABLE IF NOT EXISTS samples_1d (ts TIMESTAMP, point_id LONG, avg_v DOUBLE, max_v DOUBLE, min_v DOUBLE, cnt LONG) timestamp(ts) PARTITION BY DAY" | Out-Null
Write-Host "[downsample] 建表完成（samples_1m/1h/1d）"

# 2. 原始 → 1m（raw_days 之前的样本）
$r1 = Exec-Q "INSERT INTO samples_1m SELECT ts, point_id, avg(value_double) avg_v, max(value_double) max_v, min(value_double) min_v, count() cnt FROM samples WHERE ts < dateadd('d', -$RawDays, now()) SAMPLE BY 1m"
Write-Host "[downsample] raw→1m（$RawDays 天前）：$r1"

# 3. 1m → 1h（minute_days 之前的样本）
$r2 = Exec-Q "INSERT INTO samples_1h SELECT ts, point_id, avg(avg_v) avg_v, max(max_v) max_v, min(min_v) min_v, sum(cnt) cnt FROM samples_1m WHERE ts < dateadd('d', -$MinuteDays, now()) SAMPLE BY 1h"
Write-Host "[downsample] 1m→1h（$MinuteDays 天前）：$r2"

# 4. 1h → 1d（hour_days 之前的样本）
$r3 = Exec-Q "INSERT INTO samples_1d SELECT ts, point_id, avg(avg_v) avg_v, max(max_v) max_v, min(min_v) min_v, sum(cnt) cnt FROM samples_1h WHERE ts < dateadd('d', -$HourDays, now()) SAMPLE BY 1d"
Write-Host "[downsample] 1h→1d（$HourDays 天前）：$r3"

# 5. 统计
$cnt = Exec-Q "SELECT count() FROM samples_1m"
Write-Host "[downsample] samples_1m 行数：$cnt"

# 6. 物理删除超期原始样本（FR-HIST-07：超过 hour_days 的原始样本降采样后删除；非操作员功能，审计记录）
$del = Exec-Q "DELETE FROM samples WHERE ts < dateadd('d', -$HourDays, now())"
Write-Host "[downsample] 删除超期原始样本（$HourDays 天前）：$del"

# 7. 审计：写降采样/删除记录（append-only 日志）
$auditLine = "$(Get-Date -Format 'yyyy-MM-dd HH:mm:ss') downsample rawDays=$RawDays minuteDays=$MinuteDays hourDays=$HourDays deleted=$del"
$auditLine | Add-Content (Join-Path (Split-Path -Parent $PSScriptRoot) 'build\logs\downsample_audit.log')
Write-Host "[downsample] 审计已记录"
