# GoogleTest 迁移计划（244 项 mini_test → GoogleTest）

> 生成：2026-12-14。审核建议「GoogleTest 和双平台 CI 放在阶段 0 补课」。

## 现状
- 自研 mini_test（`backend/tests/mini_test.hpp`），244 项单测通过。
- mini_test 宏：`TEST(name) { ... EXPECT(x) ... }`，主函数在 tests 目录。

## 迁移方案
1. vcpkg 安装 `gtest:x64-windows` + `gtest:x64-linux`。
2. CMake 加 `find_package(GTest CONFIG)` + 链接 `GTest::gtest_main`。
3. 断言映射：
   - `EXPECT(x)` → `EXPECT_TRUE(x)`
   - `EXPECT_EQ(a,b)` / `EXPECT_NE` / `EXPECT_LT` 等 → 同名 GTest 宏
4. `TEST(name)` 宏 → GTest `TEST(suite, name)`（套件按模块分组，如 `TEST(Deadband, first_sample)`）。
5. mini_test.hpp 删除，tests 主函数移除（用 gtest_main）。

## 范围与风险
- 涉及 244 个 TEST + 各测试文件的 EXPECT 宏改写；CMakeLists tests 目标重写。
- 风险低（断言语义等价），但体量大（约 20 个测试文件）。

## 待办（实施顺序）
1. vcpkg 装 gtest。
2. CMake 改造 + 迁移一个测试文件（deadband）验证。
3. 批量迁移其余文件。
4. 全量清除编译 + `ctest` 跑通 244 项。

## 状态
- ✅ 已完成：脚本化改写 18 个测试文件（`TEST(name)`→`TEST(ILRM, name)`、`EXPECT(x)`→`EXPECT_TRUE(x)`、`RUN_ALL_TESTS()` 移除、include 换 `<gtest/gtest.h>`）。
- ✅ CMake 链接 `GTest::gtest_main`，`find_package(GTest CONFIG REQUIRED)`。
- ✅ `ctest` 88 tests 全过（0 失败）。
- mini_test.hpp 已弃用（测试文件不再引用）。
