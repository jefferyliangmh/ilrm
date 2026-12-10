#include "ilrm/hist/ilp_writer.hpp"

#include <cstring>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#pragma comment(lib, "ws2_32.lib")
using socklen_t = int;
#else
#include <arpa/inet.h>
#include <netdb.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#define SOCKET int
#define INVALID_SOCKET (-1)
#define SOCKET_ERROR (-1)
#endif

#include "ilrm/hist/ilp.hpp"

namespace ilrm::hist {

namespace {
#ifdef _WIN32
struct WsaGuard {
  WsaGuard() { WSADATA d; WSAStartup(MAKEWORD(2, 2), &d); }
  ~WsaGuard() { WSACleanup(); }
};
#endif
}

IlpWriter::~IlpWriter() { close(); }

void IlpWriter::close() {
  if (fd_ >= 0) {
#ifdef _WIN32
    closesocket(fd_);
#else
    ::close(fd_);
#endif
    fd_ = -1;
  }
}

bool IlpWriter::connect() {
  if (fd_ >= 0) return true;
#ifdef _WIN32
  static WsaGuard g;
#endif
  struct addrinfo hints;
  std::memset(&hints, 0, sizeof hints);
  hints.ai_family = AF_UNSPEC;
  hints.ai_socktype = SOCK_STREAM;
  struct addrinfo* res = nullptr;
  const std::string port = std::to_string(cfg_.port);
  if (getaddrinfo(cfg_.host.c_str(), port.c_str(), &hints, &res) != 0) return false;

  for (struct addrinfo* p = res; p; p = p->ai_next) {
    const int fd = static_cast<int>(socket(p->ai_family, p->ai_socktype, p->ai_protocol));
    if (fd < 0) continue;
    if (::connect(fd, p->ai_addr, static_cast<socklen_t>(p->ai_addrlen)) == 0) {
      fd_ = fd;
      freeaddrinfo(res);
      return true;
    }
#ifdef _WIN32
    closesocket(fd);
#else
    ::close(fd);
#endif
  }
  freeaddrinfo(res);
  return false;
}

bool IlpWriter::send(const std::string& payload) {
  if (fd_ < 0 && !connect()) return false;
  std::size_t off = 0;
  while (off < payload.size()) {
    const std::size_t n = payload.size() - off;
#ifdef _WIN32
    const int sent = ::send(fd_, payload.data() + off, static_cast<int>(n), 0);
#else
    const ssize_t sent = ::send(fd_, payload.data() + off, n, 0);
#endif
    if (sent <= 0) {
      close(); // 连接失败：关闭，丢弃本批（计数），下次重连
      return false;
    }
    off += static_cast<std::size_t>(sent);
  }
  return true;
}

void IlpWriter::write(const Sample& s) {
  buf_ += ilp_line(s);
  ++line_count_;

  const bool size_threshold = buf_.size() >= cfg_.max_bytes;
  const bool line_threshold = line_count_ >= cfg_.max_lines;
  const bool age_threshold = (s.ingress_ts_ns - last_flush_ns_) >= cfg_.max_age_ns;
  if (size_threshold || line_threshold || age_threshold) {
    flush();
  }
}

void IlpWriter::flush() {
  if (buf_.empty()) return;
  if (send(buf_)) {
    written_ += line_count_;
  } else {
    dropped_ += line_count_; // 连接失败：丢弃并计数（FR-FLOW-03 进入系统健康）
  }
  buf_.clear();
  line_count_ = 0;
  last_flush_ns_ = 0; // 简化：以样本时间驱动；生产实现用单调时钟
}

} // namespace ilrm::hist
