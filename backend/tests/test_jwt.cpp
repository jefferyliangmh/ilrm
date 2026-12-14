// JWT/RBAC 纯逻辑测试（FR-SEC-02/03）。
#include <string>
#include <vector>

#include "ilrm/security/jwt.hpp"
#include <gtest/gtest.h>

using namespace ilrm::security;

TEST(ILRM, base64url_decode_ascii) {
  EXPECT_EQ(base64url_decode("aGVsbG8"), std::string("hello"));
  EXPECT_EQ(base64url_decode("d29ybGQ"), std::string("world"));
}

TEST(ILRM, base64url_decode_url_safe_chars) {
  // 0xFB,0xEF,0xBF → base64 "+++/" → base64url "---_"
  const std::string out = base64url_decode("---_");
  EXPECT_EQ(out.size(), static_cast<size_t>(3));
  EXPECT_EQ(static_cast<unsigned char>(out[0]), 0xFB);
  EXPECT_EQ(static_cast<unsigned char>(out[1]), 0xEF);
  EXPECT_EQ(static_cast<unsigned char>(out[2]), 0xBF);
}

TEST(ILRM, jwt_split_valid) {
  const auto p = jwt_split("abc.def.ghi");
  EXPECT_TRUE(p.valid);
  EXPECT_EQ(p.header, std::string("abc"));
  EXPECT_EQ(p.payload, std::string("def"));
  EXPECT_EQ(p.signature, std::string("ghi"));
}

TEST(ILRM, jwt_split_invalid) {
  EXPECT_TRUE(!jwt_split("abc.def").valid);  // 缺签名
  EXPECT_TRUE(!jwt_split("abc").valid);      // 缺两段
  EXPECT_TRUE(!jwt_split("").valid);
}

TEST(ILRM, jwt_expired_check) {
  EXPECT_TRUE(jwt_expired(100, 200));   // exp 已过
  EXPECT_TRUE(jwt_expired(200, 200));   // 刚好到期（<= 即过期）
  EXPECT_TRUE(!jwt_expired(300, 200));  // 未到期
}

TEST(ILRM, rbac_has_role) {
  const std::vector<std::string> roles = {"operator", "engineer"};
  EXPECT_TRUE(has_role(roles, "operator"));
  EXPECT_TRUE(has_role(roles, "engineer"));
  EXPECT_TRUE(!has_role(roles, "admin"));
  EXPECT_TRUE(!has_role({}, "operator")); // 空角色
}
