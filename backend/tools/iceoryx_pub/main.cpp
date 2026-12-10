// iceoryx2 本机数据面演示（发布侧）：acq 模块将样本写入共享内存（零拷贝）。
// 用法：先启动 RouDi（iox-roudi），再运行本程序；订阅侧 iceoryx_sub 读取。
extern "C" {
#include "iceoryx_binding_c/runtime.h"
#include "iceoryx_binding_c/publisher.h"
}

#include <chrono>
#include <cstring>
#include <cstdio>
#include <thread>

#include "ilrm/common/sample.hpp"

using namespace ilrm;

int main() {
  iox_runtime_init("ilrm-pub");
  iox_pub_storage_t storage;
  iox_pub_options_t opts;
  iox_pub_options_init(&opts);
  opts.historyCapacity = 1;
  opts.subscriberTooSlowPolicy = ConsumerTooSlowPolicy_DISCARD_OLDEST_DATA;

  iox_pub_t pub = iox_pub_init(&storage, "ilrm", "samples", "data", &opts);
  if (!pub) { std::fprintf(stderr, "[iceoryx-pub] 初始化失败（RouDi 是否运行？）\n"); return 1; }

  std::fprintf(stderr, "[iceoryx-pub] 发布 Sample 到 iceoryx2 服务 ilrm/samples/data\n");

  for (int i = 1; i <= 5; i++) {
    Sample s;
    s.point_id = 1;
    s.value_type = static_cast<uint8_t>(ValueType::Double);
    s.value_double = i * 10.0;
    s.sequence = static_cast<uint64_t>(i);
    s.quality = static_cast<uint8_t>(Quality::Good);

    void* payload = nullptr;
    if (iox_pub_loan_chunk(pub, &payload, static_cast<uint32_t>(sizeof(Sample))) == AllocationResult_SUCCESS) {
      std::memcpy(payload, &s, sizeof(Sample));
      iox_pub_publish_chunk(pub, payload);
      std::fprintf(stderr, "[iceoryx-pub] 已发布 seq=%llu value=%.1f\n",
          static_cast<unsigned long long>(s.sequence), s.value_double);
    } else {
      std::fprintf(stderr, "[iceoryx-pub] 分配 chunk 失败\n");
    }
    std::this_thread::sleep_for(std::chrono::seconds(1));
  }

  iox_pub_deinit(pub);
  return 0;
}
