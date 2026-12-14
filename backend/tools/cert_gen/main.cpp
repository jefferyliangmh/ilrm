// 证书体系生成 + 到期检查工具（FR-SEC-04/05）：生成 CA、服务器证书、客户端证书，
// 写 PEM 到 config/certs/，并用 cert_expiry 模块检查服务器证书到期。
// 输出：ca.crt, server.crt/server.key, client.crt/client.key。
#include <openssl/evp.h>
#include <openssl/pem.h>
#include <openssl/rsa.h>
#include <openssl/x509.h>
#include <openssl/x509v3.h>

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <ctime>

#include "ilrm/security/cert_expiry.hpp"

#ifdef _WIN32
static time_t gm_time(struct tm* t) { return _mkgmtime(t); }
#else
static time_t gm_time(struct tm* t) { return timegm(t); }
#endif

namespace {

uint64_t now_ns() {
  return static_cast<uint64_t>(
      std::chrono::duration_cast<std::chrono::nanoseconds>(
          std::chrono::system_clock::now().time_since_epoch()).count());
}

bool asn1_time_to_ns(const ASN1_TIME* t, uint64_t& out) {
  struct tm tm;
  if (!ASN1_TIME_to_tm(t, &tm)) return false;
  out = static_cast<uint64_t>(gm_time(&tm)) * 1'000'000'000ULL;
  return true;
}

EVP_PKEY* gen_key() {
  EVP_PKEY* pkey = nullptr;
  EVP_PKEY_CTX* ctx = EVP_PKEY_CTX_new_id(EVP_PKEY_RSA, nullptr);
  EVP_PKEY_keygen_init(ctx);
  EVP_PKEY_CTX_set_rsa_keygen_bits(ctx, 2048);
  EVP_PKEY_keygen(ctx, &pkey);
  EVP_PKEY_CTX_free(ctx);
  return pkey;
}

// 添加 X.509 扩展（签名前）
void add_ext(X509* cert, X509* issuer, int nid, const char* value) {
  X509V3_CTX ctx;
  X509V3_set_ctx(&ctx, issuer, cert, nullptr, nullptr, 0);
  X509_EXTENSION* ext = X509V3_EXT_conf_nid(nullptr, &ctx, nid, const_cast<char*>(value));
  if (ext) { X509_add_ext(cert, ext, -1); X509_EXTENSION_free(ext); }
}

enum class Kind { CA, Server, Client };

// 生成证书；issuer 为空则自签，否则用 issuer 私钥签发
X509* make_cert(EVP_PKEY* key, const char* cn, int days, X509* issuer, EVP_PKEY* issuer_key, Kind kind) {
  static uint64_t serial = 1;
  X509* cert = X509_new();
  X509_set_version(cert, 2);
  ASN1_INTEGER_set(X509_get_serialNumber(cert), static_cast<long>(serial++));
  X509_gmtime_adj(X509_getm_notBefore(cert), 0);
  X509_gmtime_adj(X509_getm_notAfter(cert), static_cast<long>(days) * 86400L);
  X509_set_pubkey(cert, key);
  X509_NAME* name = X509_get_subject_name(cert);
  X509_NAME_add_entry_by_txt(name, "CN", MBSTRING_ASC,
      reinterpret_cast<const unsigned char*>(cn), -1, -1, 0);
  if (issuer) X509_set_issuer_name(cert, X509_get_subject_name(issuer));
  else X509_set_issuer_name(cert, name);

  // 扩展（签名前）
  if (kind == Kind::CA) {
    add_ext(cert, issuer ? issuer : cert, NID_basic_constraints, "critical,CA:TRUE");
    add_ext(cert, issuer ? issuer : cert, NID_key_usage, "critical,keyCertSign,cRLSign");
  } else if (kind == Kind::Server) {
    add_ext(cert, issuer, NID_basic_constraints, "CA:FALSE");
    add_ext(cert, issuer, NID_ext_key_usage, "serverAuth");
    // OPC UA 需要 ApplicationUri（URI 类型 SAN）+ 主机名/IP
    // 云端部署：SAN 增加公网 IP 47.100.177.44，本机 C++ 进程连云端 TLS 时证书校验通过
    add_ext(cert, issuer, NID_subject_alt_name, "URI:urn:ilrm:opcua-server,DNS:localhost,IP:127.0.0.1,IP:47.100.177.44");
  } else {
    add_ext(cert, issuer, NID_basic_constraints, "CA:FALSE");
    add_ext(cert, issuer, NID_ext_key_usage, "clientAuth");
    add_ext(cert, issuer, NID_subject_alt_name, "URI:urn:ilrm:opcua-client,DNS:localhost,IP:127.0.0.1");
  }

  X509_sign(cert, issuer_key ? issuer_key : key, EVP_sha256());
  return cert;
}

bool write_x509(const char* path, X509* cert) {
  BIO* bio = BIO_new_file(path, "wb");
  if (!bio) return false;
  const int ok = PEM_write_bio_X509(bio, cert);
  BIO_free(bio);
  return ok == 1;
}

bool write_key(const char* path, EVP_PKEY* key) {
  BIO* bio = BIO_new_file(path, "wb");
  if (!bio) return false;
  const int ok = PEM_write_bio_PrivateKey(bio, key, nullptr, nullptr, 0, nullptr, nullptr);
  BIO_free(bio);
  return ok == 1;
}

} // namespace

int main() {
  const char* dir = "D:/RW/ilrm/config/certs/";
  const std::string prefix = std::string(dir);

  // 1. CA（自签，10 年）
  EVP_PKEY* ca_key = gen_key();
  X509* ca = make_cert(ca_key, "ILRM-CA", 3650, nullptr, nullptr, Kind::CA);

  // 2. 服务器证书（CA 签发，30 天）；CN=公网 IP 使 MQTT 客户端 hostname 验证通过（enableServerCertAuth=1）
  EVP_PKEY* server_key = gen_key();
  X509* server = make_cert(server_key, "47.100.177.44", 30, ca, ca_key, Kind::Server);

  // 3. 客户端证书（CA 签发，30 天）；CN = Edge Node ID（SR-02 设备证书身份绑定 Sparkplug Edge Node ID）
  EVP_PKEY* client_key = gen_key();
  X509* client = make_cert(client_key, "ilrm-collector-1", 30, ca, ca_key, Kind::Client);

  // 4. 写 PEM
  write_x509((prefix + "ca.crt").c_str(), ca);
  write_x509((prefix + "server.crt").c_str(), server);
  write_key((prefix + "server.key").c_str(), server_key);
  write_x509((prefix + "client.crt").c_str(), client);
  write_key((prefix + "client.key").c_str(), client_key);

  // 5. 检查服务器证书到期
  uint64_t not_after_ns = 0;
  asn1_time_to_ns(X509_get0_notAfter(server), not_after_ns);
  const int64_t days = ilrm::security::expiry_days(not_after_ns, now_ns());
  const int level = ilrm::security::expiry_level(not_after_ns, now_ns(), 30);

  std::fprintf(stderr, "[cert-gen] 已生成 CA/服务器/客户端证书到 config/certs/\n");
  std::fprintf(stderr, "[cert-gen] 服务器证书到期检查：剩余 %lld 天，级别 %d（0=正常 1=过期 2=即将到期）\n",
      static_cast<long long>(days), level);

  X509_free(client); X509_free(server); X509_free(ca);
  EVP_PKEY_free(client_key); EVP_PKEY_free(server_key); EVP_PKEY_free(ca_key);
  return 0;
}
