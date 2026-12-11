# ILRM 浸泡测试脚本（阶段5）：启动全链路 + 周期健康/资源/数据完整性检查 + CSV 记录。
# 用法：.\scripts\soak_test.ps1 [-IntervalSec 300] [-DurationMin 0]
#   IntervalSec  检查间隔（秒），默认 300
#   DurationMin  总时长（分钟），0=无限运行（Ctrl-C 停止）
# 验证目标（7×24h）：内存/磁盘无泄漏、时间戳单调、报警/历史无丢失。
param([int]$IntervalSec = 300, [int]$DurationMin = 0)

$ErrorActionPreference = 'Continue'

# 1. 确保全链路运行（复用 startup.ps1）
$health = (curl.exe -sS --max-time 5 "http://127.0.0.1:8080/api/health") 2>$null
if ($health -ne 'ok') {
  Write-Host "[soak] 网关未运行，调用 startup.ps1 启动全链路..."
  & (Join-Path $PSScriptRoot 'startup.ps1') -SkipBuild -NoBrowser
}

# 2. 初始化 CSV 日志
$log = "D:\RW\ilrm\build\logs\soak_$(Get-Date -Format 'yyyyMMdd_HHmmss').csv"
"时间,health,点数,QuestDB行数,max_ts,uns_edge_MB,hist_writer_MB,gateway_MB,opcua_MB,modbus_MB" | Out-File -Encoding utf8 $log
Write-Host "[soak] 日志：$log（间隔 $IntervalSec 秒）"

$lastCount = 0
$lastTs = 0
$deadline = if ($DurationMin -gt 0) { (Get-Date).AddMinutes($DurationMin) } else { $null }

function Get-MemMB([string]$name) {
  $p = Get-Process -Name $name -ErrorAction SilentlyContinue
  if ($p) { return [math]::Round($p.WorkingSet64 / 1MB, 1) } else { return 0 }
}

while ($true) {
  $now = Get-Date -Format 'HH:mm:ss'
  $health = (curl.exe -sS --max-time 5 "http://127.0.0.1:8080/api/health") 2>$null
  $points = (curl.exe -sS --max-time 5 "http://127.0.0.1:8080/api/points") 2>$null
  $pc = if ($points -match '"count":(\d+)') { [int]$Matches[1] } else { 0 }
  $q = (curl.exe -sS --max-time 8 --get --data-urlencode "query=SELECT count() c, max(CAST(ts AS LONG)) m FROM samples" "http://47.100.177.44:9000/exec") 2>$null
  $qc = if ($q -match '"dataset":\[\[(\d+),(\d+)') { [long]$Matches[1] } else { 0 }
  $qt = if ($q -match '"dataset":\[\[(\d+),(\d+)') { [long]$Matches[2] } else { 0 }

  $m1 = Get-MemMB 'ilrm_uns_edge'
  $m2 = Get-MemMB 'ilrm_hist_writer'
  $m3 = Get-MemMB 'ilrm_gateway'
  $m4 = Get-MemMB 'ilrm_opcua_client'
  $m5 = Get-MemMB 'ilrm_modbus_client'

  # 数据完整性：时间戳单调 + 行数增长
  $mono = if ($lastTs -gt 0 -and $qt -lt $lastTs) { 'BACKWARD' } else { 'OK' }
  $growth = if ($lastCount -gt 0) { $qc - $lastCount } else { 0 }

  $line = "$now,$health,$pc,$qc,$qt,$m1,$m2,$m3,$m4,$m5"
  Add-Content -Encoding utf8 $log $line
  Write-Host ("[soak {0}] health={1} points={2} q={3}(+{4}/int) ts={5}({6}) mem[uns/hist/gw]={7}/{8}/{9}MB" -f `
    $now, $health, $pc, $qc, $growth, $qt, $mono, $m1, $m2, $m3)

  # 失败判定
  if ($health -ne 'ok') { Write-Host "[soak] [FAIL] health=$health" -ForegroundColor Red }
  if ($pc -lt 300) { Write-Host "[soak] [FAIL] 点数过少 $pc" -ForegroundColor Red }
  if ($mono -eq 'BACKWARD') { Write-Host "[soak] [FAIL] 时间戳倒退" -ForegroundColor Red }

  $lastCount = $qc
  $lastTs = $qt

  if ($deadline -and (Get-Date) -ge $deadline) { Write-Host "[soak] 达到时长 $DurationMin 分钟，结束"; break }
  Start-Sleep -Seconds $IntervalSec
}
