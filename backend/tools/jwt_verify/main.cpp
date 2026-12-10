// JWT RS256 签名验证工具（OIDC 资源服务器侧，FR-SEC-02/03）：
// 用法：jwt_verify <token> <jwks.json>
// 流程：拆分 JWT → 从 JWKS 取 RSA 公钥 → 验证 RS256 签名 → 解析 payload 校验 exp + 角色。
#include <openssl/evp.h>
#include <openssl/rsa.h>
#include <json/json.h>

#include <cstdio>
#include <cstring>
#include <ctime>
#include <fstream>
#include <sstream>
#include <string>

#include "ilrm/security/jwt.hpp"

using namespace ilrm::security;

int main(int argc, char** argv) {
  if (argc < 3) { std::fprintf(stderr, "用法: jwt_verify <token> <jwks.json>\n"); return 1; }
  const std::string token = argv[1];

  // 1. 拆分 JWT
  const JwtParts parts = jwt_split(token);
  if (!parts.valid) { std::fprintf(stderr, "[jwt-verify] JWT 结构无效\n"); return 1; }

  // 2. 读 JWKS；按 JWT 头的 kid + alg=RS256 匹配公钥
  std::ifstream f(argv[2]);
  Json::Value root;
  Json::CharReaderBuilder rb;
  std::string errs;
  if (!Json::parseFromStream(rb, f, &root, &errs) || !root.isMember("keys") || root["keys"].empty()) {
    std::fprintf(stderr, "[jwt-verify] JWKS 解析失败\n"); return 1;
  }

  // 解析 header 取 kid
  Json::Value hdr;
  {
    std::istringstream hs(base64url_decode(parts.header));
    Json::parseFromStream(rb, hs, &hdr, &errs);
  }
  const std::string want_kid = hdr.isMember("kid") ? hdr["kid"].asString() : "";

  const Json::Value* key = &root["keys"][0];
  for (const auto& k : root["keys"]) {
    if (k["alg"].asString() == "RS256" && (want_kid.empty() || k["kid"].asString() == want_kid)) {
      key = &k;
      break;
    }
  }
  const std::string n = base64url_decode((*key)["n"].asString());
  const std::string e = base64url_decode((*key)["e"].asString());

  // 3. 构造 RSA 公钥
  BIGNUM* bn_n = BN_bin2bn(reinterpret_cast<const unsigned char*>(n.data()), static_cast<int>(n.size()), nullptr);
  BIGNUM* bn_e = BN_bin2bn(reinterpret_cast<const unsigned char*>(e.data()), static_cast<int>(e.size()), nullptr);
  RSA* rsa = RSA_new();
  RSA_set0_key(rsa, bn_n, bn_e, nullptr);
  EVP_PKEY* pkey = EVP_PKEY_new();
  EVP_PKEY_assign_RSA(pkey, rsa);

  // 4. 验证 RS256 签名（SHA256 over "header.payload"）
  const std::string signing_input = parts.header + "." + parts.payload;
  const std::string sig = base64url_decode(parts.signature);
  EVP_MD_CTX* mdctx = EVP_MD_CTX_new();
  const int ok = EVP_DigestVerifyInit(mdctx, nullptr, EVP_sha256(), nullptr, pkey) == 1 &&
                 EVP_DigestVerifyUpdate(mdctx, signing_input.data(), signing_input.size()) == 1 &&
                 EVP_DigestVerifyFinal(mdctx, reinterpret_cast<const unsigned char*>(sig.data()), sig.size()) == 1;
  EVP_MD_CTX_free(mdctx);

  std::fprintf(stderr, ok ? "[jwt-verify] 签名有效\n" : "[jwt-verify] 签名无效\n");

  // 5. 解析 payload：exp 校验 + 角色
  const std::string payload = base64url_decode(parts.payload);
  Json::Value p;
  std::istringstream ps(payload);
  if (Json::parseFromStream(rb, ps, &p, &errs)) {
    const uint64_t exp = p.isMember("exp") ? p["exp"].asUInt64() : 0;
    const uint64_t now = static_cast<uint64_t>(std::time(nullptr));
    const std::string sub = p.isMember("sub") ? p["sub"].asString() : "(无)";
    std::fprintf(stderr, "[jwt-verify] sub=%s exp=%llu 剩余=%lld 秒\n",
        sub.c_str(), static_cast<unsigned long long>(exp),
        static_cast<long long>(static_cast<int64_t>(exp) - static_cast<int64_t>(now)));
    if (jwt_expired(exp, now)) std::fprintf(stderr, "[jwt-verify] 已过期\n");
    if (p.isMember("realm_access") && p["realm_access"].isMember("roles")) {
      const Json::Value& roles = p["realm_access"]["roles"];
      std::fprintf(stderr, "[jwt-verify] 角色: ");
      for (const auto& r : roles) std::fprintf(stderr, "%s ", r.asString().c_str());
      std::fprintf(stderr, "\n");
    }
  }

  EVP_PKEY_free(pkey);
  return ok ? 0 : 1;
}
