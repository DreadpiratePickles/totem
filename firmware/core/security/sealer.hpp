#pragma once

#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

namespace totem::security {

// Opaque sealed telemetry record. The device cannot open it: only the owner's
// private key (held off-device) can. There is no accessor that yields plaintext.
struct SealedRecord {
    std::vector<uint8_t> blob;
};

// What one append adds to a log.
struct SealResult {
    enum class Status : uint8_t { Ok, Full, Failed };
    Status status = Status::Failed;
    std::vector<SealedRecord> entries;  // empty unless Ok; the record is the last one
};

// Seal-only interface. The device seals to the owner's PUBLIC key.
// DELIBERATELY there is NO open()/decrypt()/unseal(): the device holds no private
// key and must never be able to read its own history back. Do not add one.
struct ISealer {
    // An empty blob means the record could not be sealed and must not be stored.
    virtual SealedRecord seal(const std::vector<uint8_t>& ownerPubKey,
                              const std::vector<uint8_t>& plaintext) = 0;

    // Seals a log's next record. `budget` is what the log has left, counting each entry's 4-byte
    // length frame. Anything but Ok produces no entries. By default one record is one entry; a
    // sealer with segments may put a segment header before it.
    virtual SealResult sealNext(const std::vector<uint8_t>& ownerPubKey,
                                const std::vector<uint8_t>& plaintext, std::size_t budget) {
        SealedRecord rec = seal(ownerPubKey, plaintext);
        if (rec.blob.empty()) return {SealResult::Status::Failed, {}};
        if (4 + rec.blob.size() > budget) return {SealResult::Status::Full, {}};
        SealResult out{SealResult::Status::Ok, {}};
        out.entries.push_back(std::move(rec));
        return out;
    }

    // Ends the current segment and wipes its key. Nothing to do for a sealer without segments.
    virtual void closeSegment() {}
    virtual ~ISealer() = default;
};

}  // namespace totem::security
