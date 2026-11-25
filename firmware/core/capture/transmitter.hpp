#pragma once

#include <optional>

#include "core/armory/observation.hpp"
#include "core/capture/captured_frame.hpp"

namespace totem::capture {

// The transmitter address of a captured frame, in the Armory's Mac byte order (most significant first),
// or nullopt when the frame type does not carry one at a fixed place or is too short.
//   Wi-Fi : management and data frames, address 2 at bytes [10,16). (Linux ieee80211.h: frame type
//           mask 0x000c, struct ieee80211_hdr_3addr.)
//   BLE   : legacy advertising PDUs whose payload starts with the advertiser address, bytes [2,8), least
//           significant byte first: ADV_IND, ADV_DIRECT_IND, ADV_NONCONN_IND, SCAN_RSP, ADV_SCAN_IND.
//           (Zephyr ll_sw/pdu.h.) SCAN_REQ, CONNECT_IND and extended PDUs are not decoded.
std::optional<armory::Mac> transmitterOf(const CapturedFrame& frame);

}  // namespace totem::capture
