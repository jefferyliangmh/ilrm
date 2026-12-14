# 用 Syft 生成 SBOM（SR-07：取代手写 SBOM.md，避免过时条目）
# 用法（安装 Syft 后）：powershell -File scripts/gen_sbom.ps1
param([string]$Syft = 'syft')

$root = Split-Path -Parent $PSScriptRoot
$out = Join-Path $root 'release\ilrm-sbom.json'

# 扫描后端依赖（vcpkg 安装目录）+ 前端（node_modules）
& $Syft scan "dir:$root/backend" "dir:$root/frontend" -o syft-json --file $out
if ($LASTEXITCODE -eq 0) {
  Write-Host "SBOM 已生成：$out"
} else {
  Write-Error "Syft 未安装或扫描失败；安装：winget install anchore.syft 或 scoop install syft"
}
