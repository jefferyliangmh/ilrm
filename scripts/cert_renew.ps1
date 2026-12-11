# 证书更换流程（FR-OPS-05）：备份旧证书 → 生成新密钥对/证书 → 更新各服务 → 验证新链
# 用法：powershell -File scripts/cert_renew.ps1
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$certs = Join-Path $root 'config\certs'
$certGen = Join-Path $root 'build\gateway\ilrm_cert_gen.exe'
$ts = Get-Date -Format 'yyyyMMdd_HHmmss'
$backup = Join-Path $certs "backup_$ts"

Write-Host "== 1. 备份旧证书到 $backup =="
New-Item -ItemType Directory -Force -Path $backup | Out-Null
Get-ChildItem $certs -Include *.crt,*.key,*.pem -File | Copy-Item -Destination $backup

Write-Host "== 2. 生成新密钥对 + 证书（CA 签发 30 天，CN=ilrm-collector-1）=="
if (-not (Test-Path $certGen)) { Write-Error "缺少 $certGen，请先全量编译"; exit 1 }
& $certGen
if ($LASTEXITCODE -ne 0) { Write-Error "cert_gen 失败"; exit 1 }

Write-Host "== 3. 更新服务（手动步骤，避免误操作）=="
Write-Host "  a) 上传 config/certs 到云端 EMQX：pscp config/certs/* root@47.100.177.44:/root/ilrm/config/certs/"
Write-Host "  b) 重启云端 EMQX：docker compose restart emqx emqx2 emqx3"
Write-Host "  c) 重启本机 ilrm_* 进程（网关/采集/历史/报警）"

Write-Host "== 4. 验证新链（/api/ops certDays 应≈30）=="
Write-Host "  curl http://127.0.0.1:8080/api/ops  # certDays 字段"
Write-Host "完成。如需回滚：将 $backup 内容覆盖回 $certs 后重启各服务。"
