# 报表服务端调度（FR-RPT-04）：按日/班次执行报表 → 导出 CSV 到 release/reports/
# 用法（Task Scheduler 每天/每班执行）：powershell -File scripts/report_schedule.ps1 -ReportId 1
param([int]$ReportId = 1, [string]$OutDir = '')

$root = Split-Path -Parent $PSScriptRoot
if (-not $OutDir) { $OutDir = Join-Path $root 'release\reports' }
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null

# 执行报表（/api/reports/{id}/run）
$r = curl.exe -sS --max-time 30 -X POST "http://127.0.0.1:8080/api/reports/$ReportId/run" 2>$null
if (-not $r) { Write-Error "报表执行失败"; exit 1 }

# 解析 title + rows → CSV
$json = $r | ConvertFrom-Json
$csv = "title=$($json.title)`n"
$csv += "点名,点ID,值,单位,样式`n"
foreach ($row in $json.rows) {
  $csv += "$($row.name),$($row.pointId),$($row.value),$($row.unit),$($row.style)`n"
}
$stamp = Get-Date -Format 'yyyyMMdd_HHmmss'
$out = Join-Path $OutDir "report-$ReportId-$stamp.csv"
$csv | Out-File -FilePath $out -Encoding utf8

# 审计
"$(Get-Date -Format 'yyyy-MM-dd HH:mm:ss') report_id=$ReportId output=$out" | Add-Content (Join-Path $root 'build\logs\report_schedule.log')
Write-Host "报表已生成：$out"
