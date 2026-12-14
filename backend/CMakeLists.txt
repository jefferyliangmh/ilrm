cmake_minimum_required(VERSION 3.28)
project(ilrm LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(MSVC)
  add_compile_options(/utf-8 /W4)
else()
  add_compile_options(-Wall -Wextra)
endif()

option(ILRM_BUILD_TESTS "构建核心单元测试" ON)
option(ILRM_BUILD_GATEWAY "构建 rt-gateway（需 Drogon）" ON)
option(ILRM_BUILD_HIST_WRITER "构建历史写入器" ON)
option(ILRM_BUILD_UNS_EDGE "构建 Sparkplug 边缘节点（需 paho-mqtt）" ON)
option(ILRM_BUILD_OPCUA "构建 OPC UA 采集（需 open62541）" ON)
option(ILRM_BUILD_MODBUS "构建 Modbus 采集（需 libmodbus）" ON)

# ---- 核心纯逻辑库（无外部依赖）----
add_library(ilrm_core STATIC
  src/alarm/state_machine.cpp
  src/alarm/limit_detector.cpp
  src/normalize/deadband.cpp
  src/normalize/quality_map.cpp
  src/sim/simulator.cpp
  src/hist/ilp_writer.cpp
)
target_include_directories(ilrm_core PUBLIC include)
if(WIN32)
  target_link_libraries(ilrm_core PUBLIC ws2_32)
endif()

# ---- 垂直薄片演示（模拟器→归一化→报警→CSV）----
add_executable(ilrm_simdemo tools/simdemo/main.cpp)
target_link_libraries(ilrm_simdemo PRIVATE ilrm_core)

# ---- 合并单进程数据面（B2 方案：采集→有界队列→报警/历史→网关，节点内不回环公网 MQTT）----
option(ILRM_BUILD_NODE "构建合并单进程数据面 ilrm_node" ON)
if(ILRM_BUILD_NODE)
  find_package(Drogon CONFIG)
  find_package(PostgreSQL)
  find_package(protobuf CONFIG)
  if(Drogon_FOUND AND PostgreSQL_FOUND AND protobuf_FOUND)
    add_executable(ilrm_node src/node/node_main.cpp generated/realtime.pb.cc)
    target_include_directories(ilrm_node PRIVATE ${CMAKE_SOURCE_DIR}/generated)
    target_link_libraries(ilrm_node PRIVATE ilrm_core Drogon::Drogon PostgreSQL::PostgreSQL protobuf::libprotobuf)
  else()
    message(STATUS "Drogon/PostgreSQL/protobuf 未找到，跳过 ilrm_node")
  endif()
endif()

# ---- 历史写入器（订阅 EMQX Sparkplug → ILP → QuestDB）----
if(ILRM_BUILD_HIST_WRITER)
  find_package(eclipse-paho-mqtt-c CONFIG)
  if(eclipse-paho-mqtt-c_FOUND)
    add_executable(ilrm_hist_writer
      src/hist/hist_writer_main.cpp
      src/hist/ilp_writer.cpp
    )
    target_link_libraries(ilrm_hist_writer PRIVATE ilrm_core eclipse-paho-mqtt-c::paho-mqtt3cs)
    if(WIN32)
      target_link_libraries(ilrm_hist_writer PRIVATE ws2_32)
    endif()
  else()
    message(STATUS "paho-mqtt 未找到，跳过 ilrm_hist_writer（vcpkg install paho-mqtt 后重配置）")
  endif()
endif()

# ---- 报警引擎（FR-ALARM 运行时流水线：订阅 NDATA → 检测 → 状态机 → PostgreSQL）----
if(ILRM_BUILD_HIST_WRITER)
  find_package(eclipse-paho-mqtt-c CONFIG)
  find_package(PostgreSQL)
  find_package(JsonCpp CONFIG)
  if(eclipse-paho-mqtt-c_FOUND AND PostgreSQL_FOUND AND JsonCpp_FOUND)
    add_executable(ilrm_alarm_engine src/alarm_engine/alarm_engine_main.cpp)
    target_link_libraries(ilrm_alarm_engine PRIVATE ilrm_core eclipse-paho-mqtt-c::paho-mqtt3cs PostgreSQL::PostgreSQL JsonCpp::JsonCpp)
  else()
    message(STATUS "paho-mqtt/PostgreSQL/JsonCpp 未找到，跳过 ilrm_alarm_engine")
  endif()
endif()

# ---- Sparkplug 边缘节点（paho-mqtt，阶段 2 厂级总线）----
if(ILRM_BUILD_UNS_EDGE)
  find_package(eclipse-paho-mqtt-c CONFIG)
  if(eclipse-paho-mqtt-c_FOUND)
    add_executable(ilrm_uns_edge src/uns_edge/uns_edge.cpp)
    target_link_libraries(ilrm_uns_edge PRIVATE ilrm_core eclipse-paho-mqtt-c::paho-mqtt3cs)

    # 心跳监控（主备冗余集成，阶段 4）
    add_executable(ilrm_heartbeat_monitor tools/heartbeat_monitor/main.cpp)
    target_link_libraries(ilrm_heartbeat_monitor PRIVATE ilrm_core eclipse-paho-mqtt-c::paho-mqtt3cs)

    # 备份采集器（FR-HA-01：主失联 3s 内真正接管发布 NBIRTH/NDATA）
    add_executable(ilrm_backup_edge tools/backup_edge/main.cpp)
    target_link_libraries(ilrm_backup_edge PRIVATE ilrm_core eclipse-paho-mqtt-c::paho-mqtt3cs)
  else()
    message(STATUS "paho-mqtt 未找到，跳过 ilrm_uns_edge")
  endif()
endif()

# ---- OPC UA 采集（open62541，阶段 3）----
option(ILRM_OPCUA_ENCRYPT "Enable OPC UA encryption (SR-01, Basic256Sha256)" OFF)
if(ILRM_BUILD_OPCUA)
  find_package(open62541 CONFIG)
  find_package(OpenSSL CONFIG)
  if(open62541_FOUND)
    add_executable(ilrm_opcua_server src/acq_opcua/opcua_demo_server.cpp)
    target_link_libraries(ilrm_opcua_server PRIVATE ilrm_core open62541::open62541 OpenSSL::Crypto)
    if(ILRM_OPCUA_ENCRYPT)
      target_compile_definitions(ilrm_opcua_server PRIVATE ILRM_OPCUA_ENCRYPT)
    endif()

    find_package(eclipse-paho-mqtt-c CONFIG)
    if(eclipse-paho-mqtt-c_FOUND)
      add_executable(ilrm_opcua_client src/acq_opcua/opcua_client_main.cpp)
      target_link_libraries(ilrm_opcua_client PRIVATE ilrm_core open62541::open62541 eclipse-paho-mqtt-c::paho-mqtt3cs OpenSSL::Crypto)
      if(ILRM_OPCUA_ENCRYPT)
        target_compile_definitions(ilrm_opcua_client PRIVATE ILRM_OPCUA_ENCRYPT)
      endif()

      # OPC UA Server 只读（FR-ACQ-02）：订阅 NDATA → 快照 → 加密暴露当前值供 SCADA 只读
      add_executable(ilrm_opcua_server_readonly src/acq_opcua/opcua_server_readonly_main.cpp)
      target_link_libraries(ilrm_opcua_server_readonly PRIVATE ilrm_core open62541::open62541 eclipse-paho-mqtt-c::paho-mqtt3cs OpenSSL::Crypto)
      if(ILRM_OPCUA_ENCRYPT)
        target_compile_definitions(ilrm_opcua_server_readonly PRIVATE ILRM_OPCUA_ENCRYPT)
      endif()

      # OPC UA 只读验收客户端（FR-ACQ-02 验收工具）：读 4841 只读服务器的点值
      add_executable(ilrm_opcua_readonly_client tools/opcua_readonly_client/main.cpp)
      target_link_libraries(ilrm_opcua_readonly_client PRIVATE ilrm_core open62541::open62541 OpenSSL::Crypto)
      if(ILRM_OPCUA_ENCRYPT)
        target_compile_definitions(ilrm_opcua_readonly_client PRIVATE ILRM_OPCUA_ENCRYPT)
      endif()
    else()
      message(STATUS "paho-mqtt 未找到，跳过 ilrm_opcua_client")
    endif()
  else()
    message(STATUS "open62541 未找到，跳过 OPC UA 采集（vcpkg install open62541 后重配置）")
  endif()
endif()

# ---- Modbus 采集（libmodbus，阶段 3）----
if(ILRM_BUILD_MODBUS)
  find_package(libmodbus CONFIG)
  if(libmodbus_FOUND)
    add_executable(ilrm_modbus_server src/acq_modbus/modbus_demo_server.cpp)
    target_link_libraries(ilrm_modbus_server PRIVATE modbus)

    find_package(eclipse-paho-mqtt-c CONFIG)
    if(eclipse-paho-mqtt-c_FOUND)
      add_executable(ilrm_modbus_client src/acq_modbus/modbus_client_main.cpp)
      target_link_libraries(ilrm_modbus_client PRIVATE ilrm_core modbus eclipse-paho-mqtt-c::paho-mqtt3cs)

      add_executable(ilrm_modbus_rtu_client src/acq_modbus/modbus_rtu_client_main.cpp)
      target_link_libraries(ilrm_modbus_rtu_client PRIVATE ilrm_core modbus eclipse-paho-mqtt-c::paho-mqtt3cs)

      add_executable(ilrm_modbus_rtu_wire tools/modbus_rtu_wire/main.cpp)
      target_link_libraries(ilrm_modbus_rtu_wire PRIVATE ws2_32)
    else()
      message(STATUS "paho-mqtt 未找到，跳过 ilrm_modbus_client")
    endif()
  else()
    message(STATUS "libmodbus 未找到，跳过 Modbus 采集（vcpkg install libmodbus 后重配置）")
  endif()
endif()

# ---- iceoryx2 本机数据面（差距①，阶段4）----
find_package(iceoryx_binding_c CONFIG)
find_package(iceoryx_posh CONFIG)
find_package(iceoryx_hoofs CONFIG)
if(iceoryx_binding_c_FOUND AND iceoryx_posh_FOUND AND iceoryx_hoofs_FOUND)
  add_executable(ilrm_iceoryx_pub tools/iceoryx_pub/main.cpp)
  target_link_libraries(ilrm_iceoryx_pub PRIVATE ilrm_core iceoryx_binding_c::iceoryx_binding_c)
  add_executable(ilrm_iceoryx_sub tools/iceoryx_sub/main.cpp)
  target_link_libraries(ilrm_iceoryx_sub PRIVATE ilrm_core iceoryx_binding_c::iceoryx_binding_c)
else()
  message(STATUS "iceoryx 未找到，跳过 iceoryx2 数据面")
endif()

# ---- 证书生成/到期检查工具（OpenSSL，阶段 3 安全）----find_package(OpenSSL CONFIG)
find_package(jsoncpp CONFIG)
if(OpenSSL_FOUND AND jsoncpp_FOUND)
  add_executable(ilrm_cert_gen tools/cert_gen/main.cpp)
  target_link_libraries(ilrm_cert_gen PRIVATE ilrm_core OpenSSL::Crypto)

  add_executable(ilrm_jwt_verify tools/jwt_verify/main.cpp)
  target_link_libraries(ilrm_jwt_verify PRIVATE ilrm_core OpenSSL::Crypto JsonCpp::JsonCpp)
else()
  message(STATUS "OpenSSL/jsoncpp 未找到，跳过安全工具")
endif()

# ---- 实时网关（Drogon + paho-mqtt，订阅 EMQX 实时 + 查 QuestDB 历史 + OTLP 指标导出）----
if(ILRM_BUILD_GATEWAY)
  find_package(Drogon CONFIG)
  find_package(eclipse-paho-mqtt-c CONFIG)
  find_package(OpenSSL CONFIG)
  find_package(PostgreSQL)
  find_package(protobuf CONFIG)
  find_package(opentelemetry-cpp CONFIG COMPONENTS sdk exporters_otlp_http)
  if(Drogon_FOUND AND eclipse-paho-mqtt-c_FOUND AND OpenSSL_FOUND AND PostgreSQL_FOUND AND protobuf_FOUND AND opentelemetry-cpp_FOUND)
    add_executable(ilrm_gateway src/gateway/gateway_main.cpp generated/realtime.pb.cc)
    target_include_directories(ilrm_gateway PRIVATE ${CMAKE_SOURCE_DIR}/generated)
    target_link_libraries(ilrm_gateway PRIVATE ilrm_core Drogon::Drogon eclipse-paho-mqtt-c::paho-mqtt3cs OpenSSL::Crypto PostgreSQL::PostgreSQL protobuf::libprotobuf opentelemetry-cpp::metrics opentelemetry-cpp::otlp_http_metric_exporter)
  else()
    message(STATUS "Drogon/paho-mqtt/OpenSSL/PostgreSQL/protobuf 未找到，跳过 ilrm_gateway")
  endif()
endif()

# ---- 核心单元测试（GoogleTest）----
if(ILRM_BUILD_TESTS)
  find_package(GTest CONFIG REQUIRED)
  add_executable(ilrm_tests
    tests/test_state_machine.cpp
    tests/test_limit_detector.cpp
    tests/test_deadband.cpp
    tests/test_quality.cpp
    tests/test_dedup_clock.cpp
    tests/test_ilp.cpp
    tests/test_sparkplug.cpp
    tests/test_spool.cpp
    tests/test_audit.cpp
    tests/test_cert_expiry.cpp
    tests/test_jwt.cpp
    tests/test_retention.cpp
    tests/test_failover.cpp
    tests/test_first_out.cpp
    tests/test_scale.cpp
    tests/test_capacity.cpp
    tests/test_sample_queue.cpp
  )
  target_include_directories(ilrm_tests PRIVATE tests)
  target_link_libraries(ilrm_tests PRIVATE ilrm_core GTest::gtest_main)
  enable_testing()
  add_test(NAME core COMMAND ilrm_tests)
endif()
