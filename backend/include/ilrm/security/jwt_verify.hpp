#pragma once
// JWT RS256 验证器（OIDC 资源服务器侧，FR-SEC-02/03）：从 JWKS 加载 RSA 公钥、验证签名、返回 claims。
// 供网关中间件与 jwt_verify 工具复用（依赖 OpenSSL + jsoncpp）。
// 注：RSA_new/RSA_set0_key 在 OpenSSL 3.0 已弃用但仍是构造 JWKS 公钥最稳妥的方式（EVP_PKEY_fromdata
// 对含前导零的 n 处理有坑），故抑制弃用警告保留此实现。
#define OPENSSL_SUPPRESS_DEPRECATED
#include <openssl/evp.h>
#include <openssl/rsa.h>
#include <json/json.h>

#include <sstream>
#include <string>

#include "ilrm/security/jwt.hpp"

namespace ilrm::security {

class JwtVerifier {
public:
  ~JwtVerifier() { if (pkey_) EVP_PKEY_free(pkey_); }

  // 从 JWKS JSON 加载 RSA 公钥（匹配 kid + alg=RS256）
  bool load_jwks(const std::string& jwks_json, const std::string& want_kid = "") {
    Json::Value root;
    Json::CharReaderBuilder rb;
    std::string errs;
    std::istringstream ss(jwks_json);
    if (!Json::parseFromStream(rb, ss, &root, &errs) || !root.isMember("keys") || root["keys"].empty())
      return false;
    const Json::Value* key = &root["keys"][0];
    for (const auto& k : root["keys"]) {
      if (k["alg"].asString() == "RS256" && (want_kid.empty() || k["kid"].asString() == want_kid)) {
        key = &k;
        break;
      }
    }
    return set_rsa_key((*key)["n"].asString(), (*key)["e"].asString());
  }

  // 验证 token；成功则把 payload 解析进 claims
  bool verify(const std::string& token, Json::Value& claims) {
    const JwtParts parts = jwt_split(token);
    if (!parts.valid || !pkey_) return false;
    const std::string signing_input = parts.header + "." + parts.payload;
    const std::string sig = base64url_decode(parts.signature);
    EVP_MD_CTX* md = EVP_MD_CTX_new();
    const int ok = EVP_DigestVerifyInit(md, nullptr, EVP_sha256(), nullptr, pkey_) == 1 &&
                   EVP_DigestVerifyUpdate(md, signing_input.data(), signing_input.size()) == 1 &&
                   EVP_DigestVerifyFinal(md, reinterpret_cast<const unsigned char*>(sig.data()), sig.size()) == 1;
    EVP_MD_CTX_free(md);
    if (!ok) return false;
    Json::CharReaderBuilder rb;
    std::string errs;
    std::istringstream ps(base64url_decode(parts.payload));
    return Json::parseFromStream(rb, ps, &claims, &errs);
  }

  // 从 claims 提取 realm 角色
  static std::vector<std::string> roles_of(const Json::Value& claims) {
    std::vector<std::string> roles;
    if (claims.isMember("realm_access") && claims["realm_access"].isMember("roles")) {
      for (const auto& r : claims["realm_access"]["roles"]) roles.push_back(r.asString());
    }
    return roles;
  }

private:
  bool set_rsa_key(const std::string& n_b64, const std::string& e_b64) {
    const std::string n = base64url_decode(n_b64);
    const std::string e = base64url_decode(e_b64);
    BIGNUM* bn_n = BN_bin2bn(reinterpret_cast<const unsigned char*>(n.data()), static_cast<int>(n.size()), nullptr);
    BIGNUM* bn_e = BN_bin2bn(reinterpret_cast<const unsigned char*>(e.data()), static_cast<int>(e.size()), nullptr);
    if (!bn_n || !bn_e) { BN_free(bn_n); BN_free(bn_e); return false; }
    RSA* rsa = RSA_new();
    RSA_set0_key(rsa, bn_n, bn_e, nullptr);
    if (pkey_) EVP_PKEY_free(pkey_);
    pkey_ = EVP_PKEY_new();
    EVP_PKEY_assign_RSA(pkey_, rsa);
    return true;
  }

  EVP_PKEY* pkey_ = nullptr;
};

} // namespace ilrm::security
