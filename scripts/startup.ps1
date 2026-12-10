# ILRM 一键启动 + 验收脚本
# 用法：.\scripts\startup.ps1 [-SkipBuild] [-NoBrowser]
# 流程：启动中间件(Docker) → 等待就绪 → 启动 uns-edge/hist-writer/gateway → 验收检查 → 打开浏览器
param([switch]$SkipBuild, [switch]$NoBrowser)

$ErrorActionPreference = 'Continue'   # docker/cmd 的 stderr 不视为致命错误；失败由显式检查判定
$root = Split-Path -Parent $PSScriptRoot
if (-not $root) { $root = 'D:\RW\ilrm' }   # -Command 调用下 $PSScriptRoot 可能为空，回退到工程根
$build = Join-Path $root 'build\gateway'
$logs  = Join-Path $root 'build\logs'
New-Item -ItemType Directory -Force -Path $logs | Out-Null

function Wait-Port([int]$port, [string]$name, [int]$timeoutSec = 60) {
  Write-Host ("等待 {0} (端口 {1})..." -f $name, $port) -NoNewline
  $deadline = (Get-Date).AddSeconds($timeoutSec)
  while ((Get-Date) -lt $deadline) {
    $t = Test-NetConnection -ComputerName 127.0.0.1 -Port $port -WarningAction SilentlyContinue
    if ($t.TcpTestSucceeded) { Write-Host " OK"; return $true }
    Start-Sleep -Seconds 1
  }
  Write-Host " 超时"; return $false
}

# ---- 1. 中间件 ----
Write-Host "== [1/5] 启动中间件 (QuestDB/PostgreSQL/EMQX) =="
docker compose -f (Join-Path $root 'docker-compose.yml') up -d questdb postgres emqx 2>$null | Out-Null
if (-not (Wait-Port 9009 "QuestDB ILP")) { Write-Error "QuestDB 未就绪"; exit 1 }

# ---- 2. 编译（可选）----
if (-not $SkipBuild) {
  Write-Host "== [2/5] 编译后台（vcpkg 工具链）=="
  $vcvars = 'd:\Program Files\Microsoft Visual Studio\18\Enterprise\VC\Auxiliary\Build\vcvars64.bat'
  $env:HTTP_PROXY=""; $env:HTTPS_PROXY=""; $env:NO_PROXY="*"
  # 用字符串拼接避免反引号转义与 && 在 PowerShell 5.1 的解析问题；&& 在 cmd 内合法
  $cmdline = 'call "' + $vcvars + '" >nul 2>&1 && cmake --build "' + $build + '" --target ilrm_uns_edge ilrm_hist_writer ilrm_gateway'
  cmd /c $cmdline 2>&1 | Select-Object -Last 3
  if ($LASTEXITCODE -ne 0) { Write-Error "编译失败"; exit 1 }
} else {
  Write-Host "== [2/5] 跳过编译 (-SkipBuild) =="
}

# ---- 3. 启动后台进程 ----
Write-Host "== [3/5] 启动后台进程 =="
# 先清理残留
Get-Process ilrm_uns_edge,ilrm_hist_writer,ilrm_gateway -ErrorAction SilentlyContinue | Stop-Process -Force -ErrorAction SilentlyContinue
Start-Sleep -Seconds 1

# 用 cmd start 分离式启动（日志重定向到 build\logs\，避免 Start-Process 重定向的兼容问题）
New-Item -ItemType Directory -Force -Path $logs | Out-Null
cmd /c ('start "" /d "' + $build + '" ilrm_uns_edge.exe > "' + (Join-Path $logs 'uns_edge.log') + '" 2>&1') | Out-Null
cmd /c ('start "" /d "' + $build + '" ilrm_hist_writer.exe > "' + (Join-Path $logs 'hist_writer.log') + '" 2>&1') | Out-Null
cmd /c ('start "" /d "' + $build + '" ilrm_gateway.exe > "' + (Join-Path $logs 'gateway.log') + '" 2>&1') | Out-Null
Write-Host "  uns-edge / hist-writer / gateway 已启动，日志在 build\logs\"

if (-not (Wait-Port 8080 "网关")) { Write-Error "网关未就绪"; exit 1 }
Start-Sleep -Seconds 4  # 等首轮 Sparkplug 数据

# ---- 4. 验收 ----
Write-Host "== [4/5] 验收检查 =="
$health = (curl.exe -sS --max-time 5 "http://127.0.0.1:8080/api/health") 2>$null
$points = (curl.exe -sS --max-time 5 "http://127.0.0.1:8080/api/points") 2>$null
Write-Host ("  /api/health -> {0}" -f $health)
Write-Host ("  /api/points -> {0}" -f $points)

$ok = $true
if ($health -ne 'ok') { Write-Host "  [FAIL] health"; $ok = $false } else { Write-Host "  [PASS] 网关健康" }
if ($points -notmatch '"count":(\d+)') { Write-Host "  [FAIL] points 格式"; $ok = $false }
else {
  $n = [int]$Matches[1]
  if ($n -lt 100) { Write-Host ("  [FAIL] 点数过少 ({0} < 100)" -f $n); $ok = $false }
  else { Write-Host ("  [PASS] 实时点数 {0}" -f $n) }
}

# 历史查询（最近 5 分钟，重试 3 次容忍网关 HttpClient 首次连接）；[long] 显式避免科学计数法
$now = [long]([DateTimeOffset]::UtcNow.ToUnixTimeMilliseconds()) * 1000000L
$from = $now - 5L * 60L * 1000000000L
$hist = $null
for ($i = 0; $i -lt 3 -and -not $hist; $i++) {
  $hist = (curl.exe -sS --max-time 15 "http://127.0.0.1:8080/api/history?points=1,2,5&from=$from&to=$now") 2>$null
  if (-not $hist) { Start-Sleep -Seconds 2 }
}
if (-not $hist) { Write-Host "  [FAIL] 历史查询无响应"; $ok = $false }
elseif ($hist -match '"rows":\[\]') { Write-Host "  [WARN] 历史为空（可能 QuestDB 尚无数据）" }
elseif ($hist -match '"rows":\[') { Write-Host "  [PASS] 历史查询有数据" }
else { Write-Host "  [FAIL] 历史查询异常"; $ok = $false }

# ---- 5. 打开浏览器 ----
if (-not $NoBrowser) {
  Write-Host "== [5/5] 打开浏览器 =="
  Start-Process "http://127.0.0.1:8080"
}

Write-Host ""
if ($ok) { Write-Host "== 验收通过 ==  http://127.0.0.1:8080" -ForegroundColor Green }
else { Write-Host "== 验收未通过（见上方 FAIL）==" -ForegroundColor Red; exit 1 }
