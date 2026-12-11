# ILRM 回滚工具（FR-ENG-03）：回滚到上一已签名版本，一条命令完成，不需从备份手工拼数据库。
# 用法：.\scripts\rollback.ps1 [-To <版本号>]（省略 -To 回滚到最近上一版）
# 流程：读 history.json → 解压目标版本 zip → 覆盖 config/ → 更新 current.json → 提示重启网关。
param([string]$To = '')

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$configDir = Join-Path $root 'config'
$releaseDir = Join-Path $root 'release'

$historyPath = Join-Path $releaseDir 'history.json'
if (-not (Test-Path $historyPath)) { Write-Error "无发布历史（先运行 publish.ps1）"; exit 1 }
$history = @(Get-Content $historyPath -Raw | ConvertFrom-Json)
if ($history.Count -lt 2) { Write-Error "只有 1 个版本，无可回滚目标"; exit 1 }

# 目标版本：指定 -To，否则上一版（history[1]，history[0] 是当前版）
$target = $To
if (-not $target) { $target = $history[1].version }
$entry = $history | Where-Object { $_.version -eq $target } | Select-Object -First 1
if (-not $entry) { Write-Error "版本 $target 不在发布历史中"; exit 1 }

$zip = Join-Path $releaseDir "ilrm-$target.zip"
if (-not (Test-Path $zip)) { Write-Error "发布包 $zip 缺失"; exit 1 }

# 解压覆盖 config（FR-ENG-03 一条命令回滚）
Write-Host "== 回滚到版本 $target"
Expand-Archive -Path $zip -DestinationPath $configDir -Force
if ($LASTEXITCODE -ne 0) { Write-Error "解压失败"; exit 1 }

# 更新 current.json
@{ version = $target; hash = $entry.hash; note = $entry.note; rolledBackAt = (Get-Date).ToUniversalTime().ToString('o') } |
  ConvertTo-Json | Set-Content (Join-Path $releaseDir 'current.json')

Write-Host "== 回滚完成：当前生效版本 $target"
Write-Host "   提示：重启 ilrm_gateway 使配置生效（gateway 启动时加载 current.json 对应发布包）"
