# 浸泡监控（P-11）：每 60s 记录进程 RSS 合计 + 云端 QuestDB 样本数 + 进程数 → build/logs/soak.csv
# 用法：powershell -File scripts/soak_monitor.ps1（后台运行，30 天）
$csv = Join-Path (Split-Path -Parent $PSScriptRoot) 'build\logs\soak.csv'
$procs = @('ilrm_uns_edge','ilrm_hist_writer','ilrm_gateway','ilrm_alarm_engine')
if (-not (Test-Path $csv)) { "timestamp,rss_bytes,process_count,samples" | Set-Content $csv }

while ($true) {
  try {
    $ts = (Get-Date).ToString('yyyy-MM-dd HH:mm:ss')
    $rss = 0; $count = 0
    foreach ($p in $procs) {
      $proc = Get-Process -Name $p -ErrorAction SilentlyContinue
      if ($proc) { $rss += $proc.WorkingSet64; $count++ }
    }
    $samples = -1
    $r = curl.exe -sS --max-time 10 --get --data-urlencode "query=SELECT count() c FROM samples" "http://47.100.177.44:9000/exec" 2>$null
    if ($r -match '"dataset":\[\[(\d+)\]\]') { $samples = [long]$Matches[1] }
    "$ts,$rss,$count,$samples" | Add-Content $csv
  } catch { /* 记录失败不中断浸泡 */ }
  Start-Sleep -Seconds 60
}
