#pragma once
// 极简自包含测试框架：仅依赖标准库，免去 GoogleTest 依赖（生产测试用 GoogleTest，见 CMake）。
// 用于本机快速验证核心纯逻辑（规则 10/12/14）。
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <string>
#include <vector>
#include <cmath>

namespace mini_test {

struct Case {
  std::string name;
  std::function<void()> fn;
};

inline std::vector<Case>& registry() { static std::vector<Case> r; return r; }
inline int& failures() { static int f = 0; return f; }
inline int& passes() { static int p = 0; return p; }

struct Registrar {
  Registrar(const std::string& n, std::function<void()> f) { registry().push_back({n, std::move(f)}); }
};

inline void expect(bool cond, const char* file, int line, const char* expr) {
  if (cond) { ++passes(); }
  else { ++failures(); std::printf("    [FAIL] %s:%d  %s\n", file, line, expr); }
}

inline void expect_near(double a, double b, double eps, const char* file, int line) {
  if (std::fabs(a - b) <= eps) { ++passes(); }
  else { ++failures(); std::printf("    [FAIL] %s:%d  near(%f, %f, eps=%f)\n", file, line, a, b, eps); }
}

} // namespace mini_test

#define TEST(name) \
  static void name(); \
  static ::mini_test::Registrar reg_##name(#name, name); \
  static void name()

#define EXPECT(cond) ::mini_test::expect((cond), __FILE__, __LINE__, #cond)
#define EXPECT_EQ(a, b) ::mini_test::expect(((a) == (b)), __FILE__, __LINE__, #a " == " #b)
#define EXPECT_NEAR(a, b, eps) ::mini_test::expect_near((a), (b), (eps), __FILE__, __LINE__)

#define RUN_ALL_TESTS() \
  int main() { \
    std::printf("running %zu test(s)\n", ::mini_test::registry().size()); \
    for (auto& c : ::mini_test::registry()) { \
      int before = ::mini_test::failures(); \
      c.fn(); \
      std::printf("[%s] %s\n", (::mini_test::failures() == before ? "PASS" : "FAIL"), c.name.c_str()); \
    } \
    std::printf("== pass=%d fail=%d ==\n", ::mini_test::passes(), ::mini_test::failures()); \
    return ::mini_test::failures() == 0 ? 0 : 1; \
  }
