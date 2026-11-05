#pragma once

// ferrum bus wire codec — a byte serialization of Value / Command / Event for the transport link
// to the web companion. Clean-room (TOTEM-defined), little-endian, length-prefixed, and the decoder
// is bounded and NEVER throws or reads out of range (malformed input -> std::nullopt).
//
// Value encoding: a 1-byte tag then the payload. Tags match the ferrum::Value variant order:
//   0 null   (no payload)
//   1 bool   (u8: 0/1)
//   2 int64  (8 bytes LE, two's complement)
//   3 double (8 bytes IEEE-754 LE)
//   4 string (u32 LE length, then UTF-8 bytes)
//   5 bytes  (u32 LE length, then bytes)
//   6 map    (u32 LE count, then count * (string key, Value)); keys emitted in std::map order
//   7 array  (u32 LE count, then count * Value)
// Command: u32 action-len + action || u8 tier || u32 nonce LE || u8 source || Value(args).
// Event:   u32 topic-len + topic || Value(data).
// Nesting is depth-limited (kMaxDepth) so a hostile input cannot overflow the stack.

#include <cstdint>
#include <optional>
#include <vector>

#include "core/bus/command.hpp"
#include "core/bus/event.hpp"
#include "core/bus/value.hpp"

namespace ferrum::wire {

inline constexpr int kMaxDepth = 32;

void encodeValue(std::vector<uint8_t>& out, const Value& v);
std::vector<uint8_t> encodeCommand(const Command& c);
std::vector<uint8_t> encodeEvent(const Event& e);

// Whole-buffer decoders: succeed only if the bytes parse AND nothing trails.
std::optional<Value> decodeValue(const std::vector<uint8_t>& in);
std::optional<Command> decodeCommand(const std::vector<uint8_t>& in);
std::optional<Event> decodeEvent(const std::vector<uint8_t>& in);

}  // namespace ferrum::wire
