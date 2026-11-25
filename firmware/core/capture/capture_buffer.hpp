#pragma once

#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "core/armory/observation.hpp"

namespace totem::capture {

// Rolling, byte-bounded store of already-framed packets (radiotap / BLE LL
// PHDR wrapped) for one linktype. When an append would push byteCount() past
// maxBytes, the OLDEST whole records are evicted until the new one fits; a
// partial record is never stored. exportPcap() renders the retained records,
// in arrival order, as a complete libpcap file.
class CaptureBuffer {
public:
    // Default byte budget (2 MiB). Public so the UI can size its buffer-fill bar against the
    // same single source of truth instead of repeating the literal.
    static constexpr size_t kDefaultMaxBytes = 2u * 1024 * 1024;

    // Each record costs about 100 bytes of heap besides its payload, so tiny frames are bounded by
    // count as well. pcapng comments repeat per packet, so their total is bounded on export.
    static constexpr size_t kMaxRecords = 8192;
    static constexpr size_t kMaxCommentBytesTotal = 256u * 1024;

    explicit CaptureBuffer(uint32_t linktype, size_t maxBytes = kDefaultMaxBytes);

    // Appends a framed packet. If framedPacket.size() > maxBytes on its own it
    // is dropped (not stored) and nothing existing is evicted. `transmitter` is the sender's
    // address when known; exportPcapng() passes it to its comment lookup.
    void append(uint64_t t_us, std::vector<uint8_t> framedPacket,
                std::optional<armory::Mac> transmitter = std::nullopt);

    size_t frameCount() const { return records_.size(); }
    // Sum of retained framedPacket sizes (payload only; excludes the 16-byte
    // pcap record headers, which the budget does not model).
    size_t byteCount() const { return bytes_; }

    // PcapWriter(linktype) over the retained records, oldest first.
    std::vector<uint8_t> exportPcap() const;

    // PcapngWriter(linktype) over the same records. commentFor gives the comment for a packet's
    // transmitter; an empty string (or an unknown transmitter) writes no comment.
    using CommentFor = std::function<std::string(const armory::Mac&)>;
    std::vector<uint8_t> exportPcapng(const CommentFor& commentFor) const;

    void clear();

private:
    struct Record {
        uint64_t t_us;
        std::vector<uint8_t> packet;
        std::optional<armory::Mac> transmitter;
    };

    uint32_t linktype_;
    size_t maxBytes_;
    size_t bytes_ = 0;
    std::deque<Record> records_;
};

}  // namespace totem::capture
