// iceoryx2 本机数据面演示（订阅侧）：uns-edge 从共享内存读取样本（零拷贝）。
// 用法：先启动 RouDi，再运行 iceoryx_pub 与本程序。
extern "C" {
#include "iceoryx_binding_c/runtime.h"
#include "iceoryx_binding_c/subscriber.h"
}

#include <cstdio>

#include "ilrm/common/sample.hpp"

using namespace ilrm;

int main() {
  iox_runtime_init("ilrm-sub");
  iox_sub_storage_t storage;
  iox_sub_options_t opts;
  iox_sub_options_init(&opts);
  opts.queueCapacity = 10;
  opts.subscribeOnCreate = true;
  opts.queueFullPolicy = QueueFullPolicy_DISCARD_OLDEST_DATA;

  iox_sub_t sub = iox_sub_init(&storage, "ilrm", "samples", "data", &opts);
  if (!sub) { std::fprintf(stderr, "[iceoryx-sub] 初始化失败（RouDi 是否运行？）\n"); return 1; }

  std::fprintf(stderr, "[iceoryx-sub] 订阅 iceoryx2 服务 ilrm/samples/data\n");

  int received = 0;
  while (received < 5) {
    const void* payload = nullptr;
    if (iox_sub_take_chunk(sub, &payload) == ChunkReceiveResult_SUCCESS) {
      const Sample* s = static_cast<const Sample*>(payload);
      std::fprintf(stderr, "[iceoryx-sub] 收到 seq=%llu value=%.1f\n",
          static_cast<unsigned long long>(s->sequence), s->value_double);
      iox_sub_release_chunk(sub, payload);
      ++received;
    }
    // 无数据时轮询（iceoryx 无阻塞等待，这里用忙轮询简化）
  }

  iox_sub_deinit(sub);
  return 0;
}
