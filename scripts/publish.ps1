# ILRM 发布包工具（FR-ENG-01/02）：打包 config → 发布包(zip) + SHA256 哈希 + RSA 签名 + 版本管理。
# 用法：.\scripts\publish.ps1 [-Key <私钥路径>] [-Note <发布说明>]
# 产物：release/ilrm-<版本>.zip + .sha256 + .sig；current.json 指向当前生效版本；history.json 记录发布历史（回滚用）。
param([string]$Key = 'D:\RW\ilrm\config\certs\client.key', [string]$Note = '')

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$configDir = Join-Path $root 'config'
$releaseDir = Join-Path $root 'release'
New-Item -ItemType Directory -Force -Path $releaseDir | Out-Null

# 版本号：UTC 时间戳（yyyyMMdd-HHmmss）
$ver = (Get-Date).ToUniversalTime().ToString('yyyyMMdd-HHmmss')
$zip = Join-Path $releaseDir "ilrm-$ver.zip"

# 1. 打包 config → zip（FR-ENG-01 发布包）
Write-Host "== 打包 config → $zip"
if (Test-Path $zip) { Remove-Item $zip }
Compress-Archive -Path (Join-Path $configDir '*') -DestinationPath $zip

# 2. SHA256 哈希（FR-ENG-01 带哈希的发布包）
$hash = (Get-FileHash $zip -Algorithm SHA256).Hash.ToLower()
$hashFile = Join-Path $releaseDir "ilrm-$ver.sha256"
"$hash  ilrm-$ver.zip" | Set-Content $hashFile
Write-Host "   SHA256: $hash"

# 3. RSA 签名（FR-ENG-02 签名；密钥不在 Web 根目录）
$sig = Join-Path $releaseDir "ilrm-$ver.sig"
$openssl = 'C:\Program Files\Git\usr\bin\openssl.exe'
if (-not (Test-Path $openssl)) { $openssl = 'openssl' }
& $openssl dgst -sha256 -sign $Key -out $sig $zip
if ($LASTEXITCODE -ne 0) { Write-Error "签名失败（密钥 $Key）"; exit 1 }
Write-Host "   已签名（$Key）"

# 4. 版本管理：current.json（当前生效）+ history.json（发布历史）
$current = @{ version = $ver; hash = $hash; note = $Note; publishedAt = (Get-Date).ToUniversalTime().ToString('o') }
$current | ConvertTo-Json | Set-Content (Join-Path $releaseDir 'current.json')

$historyPath = Join-Path $releaseDir 'history.json'
$history = @()
if (Test-Path $historyPath) { $history = @(Get-Content $historyPath -Raw | ConvertFrom-Json) }
$history = @($current) + @($history | Where-Object { $_.version -ne $ver })
$history | ConvertTo-Json | Set-Content $historyPath

Write-Host "== 发布完成：版本 $ver（history 共 $($history.Count) 版）"
