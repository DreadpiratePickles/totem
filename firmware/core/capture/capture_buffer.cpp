#include "core/capture/capture_buffer.hpp"

#include <algorithm>
#include <cstdint>
#include <utility>

#include "core/capture/pcap_writer.hpp"
#include "core/capture/pcapng_writer.hpp"

namespace totem::capture {

CaptureBuffer::CaptureBuffer(uint32_t linktype, size_t maxBytes)
    // Defense-in-depth: the append() invariant keeps bytes_ <= maxBytes_, so bytes_ + n stays <=
    // 2*maxBytes_. Clamping the budget to SIZE_MAX/2 guarantees that sum can never wrap size_t on
    // the 32-bit target, no matter what budget a caller passes. The shipped budget is 2 MiB.
    : linktype_(linktype), maxBytes_(std::min(maxBytes, SIZE_MAX / 2)) {}

void CaptureBuffer::append(uint64_t t_us, std::vector<uint8_t> framedPacket,
                           std::optional<armory::Mac> transmitter) {
    const size_t n = framedPacket.size();
    if (n > maxBytes_) return;  // can never fit; don't disturb retained records

    while (!records_.empty() && (bytes_ + n > maxBytes_ || records_.size() >= kMaxRecords)) {
        bytes_ -= records_.front().packet.size();
        records_.pop_front();
    }
    bytes_ += n;
    records_.push_back(Record{t_us, std::move(framedPacket), transmitter});
}

std::vector<uint8_t> CaptureBuffer::exportPcap() const {
    PcapWriter w(linktype_);
    for (const auto& r : records_) w.append(r.t_us, r.packet);
    return w.bytes();
}

std::vector<uint8_t> CaptureBuffer::exportPcapng(const CommentFor& commentFor) const {
    PcapngWriter w(static_cast<uint16_t>(linktype_));
    size_t commentBytes = 0;
    for (const auto& r : records_) {
        std::string comment;
        if (r.transmitter && commentFor && commentBytes < kMaxCommentBytesTotal) comment = commentFor(*r.transmitter);
        comment.resize(std::min(comment.size(), PcapngWriter::kMaxCommentBytes));
        commentBytes += comment.size();
        w.append(r.t_us, r.packet, comment);
    }
    return w.bytes();
}

void CaptureBuffer::clear() {
    records_.clear();
    bytes_ = 0;
}

}  // namespace totem::capture
