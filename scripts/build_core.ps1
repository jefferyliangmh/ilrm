# 核心纯逻辑 + 垂直薄片演示：全量清理编译 + 运行单元测试 + 运行演示（规则 14）
# 仅依赖 MSVC 与标准库，无外部依赖。
$ErrorActionPreference = 'Stop'
$root    = Split-Path -Parent $PSScriptRoot          # D:\RW\ilrm
$backend = Join-Path $root 'backend'
$build   = Join-Path $root 'build'

# 全量清理（规则 14）
if (Test-Path $build) { Remove-Item -Recurse -Force $build }
New-Item -ItemType Directory -Force -Path $build | Out-Null

$vcvars = 'd:\Program Files\Microsoft Visual Studio\18\Enterprise\VC\Auxiliary\Build\vcvars64.bat'

$libSrc = @(
  'src\alarm\state_machine.cpp',
  'src\alarm\limit_detector.cpp',
  'src\normalize\deadband.cpp',
  'src\normalize\quality_map.cpp'
)
$testSrc = @(
  'tests\test_main.cpp',
  'tests\test_state_machine.cpp',
  'tests\test_limit_detector.cpp',
  'tests\test_deadband.cpp',
  'tests\test_quality.cpp',
  'tests\test_dedup_clock.cpp',
  'tests\test_ilp.cpp',
  'tests\test_sparkplug.cpp',
  'tests\test_spool.cpp',
  'tests\test_audit.cpp',
  'tests\test_cert_expiry.cpp',
  'tests\test_jwt.cpp',
  'tests\test_retention.cpp',
  'tests\test_failover.cpp',
  'tests\test_first_out.cpp',
  'tests\test_scale.cpp',
  'tests\test_capacity.cpp'
)

$inc      = "/I `"$backend\include`" /I `"$backend\tests`""
$flags    = "/nologo /EHsc /std:c++latest /utf-8 /W4"
$libList  = ($libSrc  | ForEach-Object { "`"$backend\$_`"" }) -join ' '
$testList = ($testSrc | ForEach-Object { "`"$backend\$_`"" }) -join ' '

# 1) 单元测试
$compileTests = "cl $flags $inc $libList $testList /Fe:ilrm_tests.exe"
$cmdTests = "call `"$vcvars`" >nul 2>&1 && cd /d `"$build`" && $compileTests && ilrm_tests.exe"

# 2) 垂直薄片演示
$demoSrc = "`"$backend\tools\simdemo\main.cpp`""
$compileDemo = "cl $flags /I `"$backend\include`" $libList $demoSrc /Fe:ilrm_simdemo.exe"
$cmdDemo = "call `"$vcvars`" >nul 2>&1 && cd /d `"$build`" && $compileDemo && ilrm_simdemo.exe"

Write-Output "== [1/2] 编译并运行单元测试 =="
cmd /c $cmdTests
if ($LASTEXITCODE -ne 0) { Write-Error "单元测试失败"; exit $LASTEXITCODE }

Write-Output ""
Write-Output "== [2/2] 编译并运行垂直薄片演示（前 40 行）=="
$demoOut = cmd /c $cmdDemo 2>&1
$demoOut | Select-Object -First 40
Write-Output "  ... (演示输出截断)"
if ($LASTEXITCODE -ne 0) { Write-Error "演示运行失败"; exit $LASTEXITCODE }
exit 0
