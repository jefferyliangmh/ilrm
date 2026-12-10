#pragma once
// JWT/RBAC 安全纯逻辑（OIDC 资源服务器侧，FR-SEC-02/03）：
// base64url 解码、JWT 三段拆分、过期校验、角色判断。签名校验（RS256/JWKS）在集成层用 OpenSSL。
#include <cstdint>
#include <string>
#include <vector>

namespace ilrm::security {

// base64url 解码（无填充）：先把 -_ 替换为 +/，再用标准 base64 表
inline std::string base64url_decode(const std::string& in) {
  std::string s = in;
  for (char& c : s) { if (c == '-') c = '+'; else if (c == '_') c = '/'; }
  static const signed char kDec[256] = {
      -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1, /* 00-0F */
      -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1, /* 10-1F */
      -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,62,-1,-1,-1,63, /* 20-2F + */
      52,53,54,55,56,57,58,59,60,61,-1,-1,-1,-1,-1,-1, /* 30-3F 0-9 */
      -1, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9,10,11,12,13,14, /* 40-4F A-O */
      15,16,17,18,19,20,21,22,23,24,25,-1,-1,-1,-1,-1, /* 50-5F P-Z */
      -1,26,27,28,29,30,31,32,33,34,35,36,37,38,39,40, /* 60-6F a-o */
      41,42,43,44,45,46,47,48,49,50,51,-1,-1,-1,-1,-1, /* 70-7F p-z */
      -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
      -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
      -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
      -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
      -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
      -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
      -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
      -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
  };
  std::string out;
  int val = 0, valb = -8;
  for (unsigned char c : s) {
    if (c == '=') break;
    const signed char idx = kDec[c];
    if (idx < 0) continue;
    val = (val << 6) | idx;
    valb += 6;
    if (valb >= 0) {
      out.push_back(static_cast<char>((val >> valb) & 0xFF));
      valb -= 8;
    }
  }
  return out;
}

// JWT 三段拆分（header.payload.signature，均为 base64url 原文）
struct JwtParts {
  std::string header;
  std::string payload;
  std::string signature;
  bool valid = false;
};

inline JwtParts jwt_split(const std::string& token) {
  JwtParts p;
  const size_t first = token.find('.');
  if (first == std::string::npos) return p;
  const size_t second = token.find('.', first + 1);
  if (second == std::string::npos) return p;
  p.header = token.substr(0, first);
  p.payload = token.substr(first + 1, second - first - 1);
  p.signature = token.substr(second + 1);
  p.valid = !p.header.empty() && !p.payload.empty() && !p.signature.empty();
  return p;
}

// 过期校验：exp（秒）<= 当前（秒）即过期
inline bool jwt_expired(uint64_t exp_seconds, uint64_t now_seconds) noexcept {
  return exp_seconds <= now_seconds;
}

// RBAC：用户角色集合是否包含所需角色
inline bool has_role(const std::vector<std::string>& roles, const std::string& required) {
  for (const auto& r : roles) if (r == required) return true;
  return false;
}

} // namespace ilrm::security
