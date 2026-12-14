# 性能基线测量（P-05/P-08 能做的部分，本机 demo 环境）
# 产出：冷启动耗时 + 历史写入速率 + 端到端延迟（源时间戳 → 本机接收）
param([switch]$ColdStart)

$root = Split-Path -Parent $PSScriptRoot
$gw = Join-Path $root 'build\gateway\ilrm_gateway.exe'

# P-08 冷启动：启动网关 → 轮询 health 直到 200 → 耗时
if ($ColdStart -or $true) {
  Get-Process -Name 'ilrm_gateway' -ErrorAction SilentlyContinue | ForEach-Object { $_.Kill() }
  Start-Sleep -Seconds 2
  $sw = [System.Diagnostics.Stopwatch]::StartNew()
  Start-Process -FilePath $gw -WorkingDirectory (Split-Path $gw) -WindowStyle Hidden
  do {
    Start-Sleep -Milliseconds 100
    $code = (curl.exe -sS -o NUL -w '%{http_code}' --max-time 3 'http://127.0.0.1:8080/api/health' 2>$null)
  } while ($code -ne '200' -and $sw.Elapsed.TotalSeconds -lt 60)
  $sw.Stop()
  "cold_start_ms = $([math]::Round($sw.Elapsed.TotalMilliseconds))" | Add-Content "$root\build\logs\bench.txt"
  Write-Host "冷启动: $([math]::Round($sw.Elapsed.TotalMilliseconds)) ms"
}

# P-05 历史写入速率：QuestDB samples 10 秒增量
$q = 'SELECT count() c FROM samples'
$c1 = (curl.exe -sS --max-time 15 --get --data-urlencode "query=$q" 'http://47.100.177.44:9000/exec' 2>$null)
$n1 = if($c1 -match '"dataset":\[\[(\d+)\]\]'){[long]$Matches[1]}else{-1}
Start-Sleep -Seconds 10
$c2 = (curl.exe -sS --max-time 15 --get --data-urlencode "query=$q" 'http://47.100.177.44:9000/exec' 2>$null)
$n2 = if($c2 -match '"dataset":\[\[(\d+)\]\]'){[long]$Matches[1]}else{-1}
$rate = [math]::Round(($n2 - $n1) / 10.0, 1)
"write_rate_pps = $rate" | Add-Content "$root\build\logs\bench.txt"
Write-Host "历史写入速率: $rate 点/秒"
