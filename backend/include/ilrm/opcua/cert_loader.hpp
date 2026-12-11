#pragma once
// OPC UA 加密证书加载（SR-01：OPC UA 生产策略不得使用 None）。
// 将 PEM 证书/私钥转为 DER（open62541 UA_ByteString）。依赖 OpenSSL + open62541[openssl]。
#include <open62541/server.h>

#include <openssl/pem.h>
#include <openssl/x509.h>

#include <cstddef>

namespace ilrm::opcua {

// PEM 证书 → DER UA_ByteString（失败返回 NULL）
inline UA_ByteString load_cert_der(const char* path) {
  UA_ByteString der = UA_BYTESTRING_NULL;
  BIO* bio = BIO_new_file(path, "rb");
  if (!bio) return der;
  X509* cert = PEM_read_bio_X509(bio, nullptr, nullptr, nullptr);
  BIO_free(bio);
  if (!cert) return der;
  const int len = i2d_X509(cert, nullptr);
  if (len > 0) {
    der.data = static_cast<UA_Byte*>(UA_malloc(static_cast<size_t>(len)));
    unsigned char* p = der.data;
    i2d_X509(cert, &p);
    der.length = static_cast<size_t>(len);
  }
  X509_free(cert);
  return der;
}

// PEM 私钥 → DER UA_ByteString（失败返回 NULL）
inline UA_ByteString load_key_der(const char* path) {
  UA_ByteString der = UA_BYTESTRING_NULL;
  BIO* bio = BIO_new_file(path, "rb");
  if (!bio) return der;
  EVP_PKEY* key = PEM_read_bio_PrivateKey(bio, nullptr, nullptr, nullptr);
  BIO_free(bio);
  if (!key) return der;
  const int len = i2d_PrivateKey(key, nullptr);
  if (len > 0) {
    der.data = static_cast<UA_Byte*>(UA_malloc(static_cast<size_t>(len)));
    unsigned char* p = der.data;
    i2d_PrivateKey(key, &p);
    der.length = static_cast<size_t>(len);
  }
  EVP_PKEY_free(key);
  return der;
}

} // namespace ilrm::opcua
