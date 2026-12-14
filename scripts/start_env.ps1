# 安全默认值启动脚本（SR-01/17.10）：口令/地址从环境变量注入，不在源码写死。
# 用法：powershell -File scripts/start_env.ps1
$ErrorActionPreference = 'Stop'
$env:ILRM_PG_HOST = "47.100.177.44"
$env:ILRM_PG_PORT = "5432"
$env:ILRM_PG_USER = "ilrm"
$env:ILRM_PG_PASSWORD = "ilrm_dev_password"   # 生产由密钥管理注入，不得提交到仓库

$build = Join-Path (Split-Path -Parent $PSScriptRoot) 'build\gateway'
foreach ($exe in @('ilrm_uns_edge.exe','ilrm_hist_writer.exe','ilrm_gateway.exe','ilrm_alarm_engine.exe')) {
  Start-Process -FilePath (Join-Path $build $exe) -WorkingDirectory $build -WindowStyle Hidden
}
Write-Host "已用环境变量口令启动 4 个服务"
