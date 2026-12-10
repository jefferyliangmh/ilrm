// JWT RS256 签名验证工具（OIDC 资源服务器侧，FR-SEC-02/03）：
// 用法：jwt_verify <token> <jwks.json>
// 复用 JwtVerifier：按 kid 加载 JWKS 公钥 → 验证签名 → 校验 exp + 角色。
#include <json/json.h>

#include <cstdio>
#include <ctime>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string>

#include "ilrm/security/jwt_verify.hpp"

using namespace ilrm::security;

int main(int argc, char** argv) {
  if (argc < 3) { std::fprintf(stderr, "用法: jwt_verify <token> <jwks.json>\n"); return 1; }
  const std::string token = argv[1];

  // 1. 拆分 JWT，取 header 的 kid
  const JwtParts parts = jwt_split(token);
  if (!parts.valid) { std::fprintf(stderr, "[jwt-verify] JWT 结构无效\n"); return 1; }
  Json::CharReaderBuilder rb;
  std::string errs;
  Json::Value hdr;
  {
    std::istringstream hs(base64url_decode(parts.header));
    Json::parseFromStream(rb, hs, &hdr, &errs);
  }
  const std::string kid = hdr.isMember("kid") ? hdr["kid"].asString() : "";

  // 2. 读 JWKS + 加载公钥
  std::ifstream f(argv[2]);
  std::string jwks((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
  JwtVerifier verifier;
  if (!verifier.load_jwks(jwks, kid)) { std::fprintf(stderr, "[jwt-verify] JWKS 加载失败\n"); return 1; }

  // 3. 验证签名 + 解析 claims
  Json::Value claims;
  if (!verifier.verify(token, claims)) { std::fprintf(stderr, "[jwt-verify] 签名无效\n"); return 1; }
  std::fprintf(stderr, "[jwt-verify] 签名有效\n");

  // 4. exp 校验 + 角色
  const uint64_t exp = claims.isMember("exp") ? claims["exp"].asUInt64() : 0;
  const uint64_t now = static_cast<uint64_t>(std::time(nullptr));
  const std::string sub = claims.isMember("preferred_username")
      ? claims["preferred_username"].asString()
      : (claims.isMember("sub") ? claims["sub"].asString() : "(无)");
  std::fprintf(stderr, "[jwt-verify] sub=%s exp=%llu 剩余=%lld 秒\n",
      sub.c_str(), static_cast<unsigned long long>(exp),
      static_cast<long long>(static_cast<int64_t>(exp) - static_cast<int64_t>(now)));
  if (jwt_expired(exp, now)) std::fprintf(stderr, "[jwt-verify] 已过期\n");
  const auto roles = JwtVerifier::roles_of(claims);
  std::fprintf(stderr, "[jwt-verify] 角色: ");
  for (const auto& r : roles) std::fprintf(stderr, "%s ", r.c_str());
  std::fprintf(stderr, "\n");

  return 0;
}
