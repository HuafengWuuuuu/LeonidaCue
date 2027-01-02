#pragma once
#include <string_view>

namespace lc {
inline constexpr std::string_view bridgeVersion="0.8.83";
inline constexpr std::string_view bridgeStatusEvent="leonida.bridge.status";

struct BridgeStatus {
 unsigned chinese{},panel{},panelUnavailable{},testMode{},audio{},audioTime{};
 std::string_view target;
 unsigned catalog{};
 // Kept for the native diagnostic capture fixture and TestMode clients.
 struct Diagnostic {
  std::string_view state;
  int threshold{},npcDb{},musicDb{};
  unsigned meter{};
  bool operator==(const Diagnostic&)const=default;
 } diagnostic;
 bool operator==(const BridgeStatus&)const=default;
};
}
