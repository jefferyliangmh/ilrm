// 质量映射测试（FR-QUAL-01/02）。
#include "ilrm/normalize/quality_map.hpp"
#include "ilrm/common/quality.hpp"
#include <gtest/gtest.h>

using namespace ilrm::normalize;
using namespace ilrm;

// 构造 OPC UA StatusCode：severity 在 bit31-30。
static uint32_t mk_severity(OPCUASeverity s) {
  return static_cast<uint32_t>(s) << 30u;
}

TEST(ILRM, good_status_maps_to_good) {
  QualityInput in;
  in.opcua_status = mk_severity(OPCUASeverity::Good);
  in.source_time_present = true;
  EXPECT_EQ(map_quality(in), Quality::Good);
}

TEST(ILRM, uncertain_status_maps_to_uncertain) {
  QualityInput in;
  in.opcua_status = mk_severity(OPCUASeverity::Uncertain);
  in.source_time_present = true;
  EXPECT_EQ(map_quality(in), Quality::Uncertain);
}

TEST(ILRM, bad_status_maps_to_bad) {
  QualityInput in;
  in.opcua_status = mk_severity(OPCUASeverity::Bad);
  EXPECT_EQ(map_quality(in), Quality::Bad);
}

TEST(ILRM, session_disconnect_forces_bad) {
  QualityInput in;
  in.opcua_status = mk_severity(OPCUASeverity::Good);
  in.session_connected = false;
  EXPECT_EQ(map_quality(in), Quality::Bad);
}

TEST(ILRM, conversion_failure_forces_bad) {
  QualityInput in;
  in.opcua_status = mk_severity(OPCUASeverity::Good);
  in.conversion_ok = false;
  EXPECT_EQ(map_quality(in), Quality::Bad);
}

TEST(ILRM, out_of_impossible_range_forces_bad) {
  QualityInput in;
  in.opcua_status = mk_severity(OPCUASeverity::Good);
  in.value_in_range = false;
  EXPECT_EQ(map_quality(in), Quality::Bad);
}

TEST(ILRM, substituted_forces_bad) {
  QualityInput in;
  in.opcua_status = mk_severity(OPCUASeverity::Good);
  in.substituted = true;
  EXPECT_EQ(map_quality(in), Quality::Bad);
}

TEST(ILRM, missing_source_time_downgrades_good_to_uncertain) {
  QualityInput in;
  in.opcua_status = mk_severity(OPCUASeverity::Good);
  in.source_time_present = false;
  in.source_time_required = true;
  EXPECT_EQ(map_quality(in), Quality::Uncertain);
}

TEST(ILRM, missing_source_time_not_required_keeps_good) {
  QualityInput in;
  in.opcua_status = mk_severity(OPCUASeverity::Good);
  in.source_time_present = false;
  in.source_time_required = false;
  EXPECT_EQ(map_quality(in), Quality::Good);
}
