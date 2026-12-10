// JWT/RBAC 纯逻辑测试（FR-SEC-02/03）。
#include <string>
#include <vector>

#include "ilrm/security/jwt.hpp"
#include "mini_test.hpp"

using namespace ilrm::security;

TEST(base64url_decode_ascii) {
  EXPECT_EQ(base64url_decode("aGVsbG8"), std::string("hello"));
  EXPECT_EQ(base64url_decode("d29ybGQ"), std::string("world"));
}

TEST(base64url_decode_url_safe_chars) {
  // 0xFB,0xEF,0xBF → base64 "+++/" → base64url "---_"
  const std::string out = base64url_decode("---_");
  EXPECT_EQ(out.size(), static_cast<size_t>(3));
  EXPECT_EQ(static_cast<unsigned char>(out[0]), 0xFB);
  EXPECT_EQ(static_cast<unsigned char>(out[1]), 0xEF);
  EXPECT_EQ(static_cast<unsigned char>(out[2]), 0xBF);
}

TEST(jwt_split_valid) {
  const auto p = jwt_split("abc.def.ghi");
  EXPECT(p.valid);
  EXPECT_EQ(p.header, std::string("abc"));
  EXPECT_EQ(p.payload, std::string("def"));
  EXPECT_EQ(p.signature, std::string("ghi"));
}

TEST(jwt_split_invalid) {
  EXPECT(!jwt_split("abc.def").valid);  // 缺签名
  EXPECT(!jwt_split("abc").valid);      // 缺两段
  EXPECT(!jwt_split("").valid);
}

TEST(jwt_expired_check) {
  EXPECT(jwt_expired(100, 200));   // exp 已过
  EXPECT(jwt_expired(200, 200));   // 刚好到期（<= 即过期）
  EXPECT(!jwt_expired(300, 200));  // 未到期
}

TEST(rbac_has_role) {
  const std::vector<std::string> roles = {"operator", "engineer"};
  EXPECT(has_role(roles, "operator"));
  EXPECT(has_role(roles, "engineer"));
  EXPECT(!has_role(roles, "admin"));
  EXPECT(!has_role({}, "operator")); // 空角色
}
