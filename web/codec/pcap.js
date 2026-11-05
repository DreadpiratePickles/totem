// Classic libpcap parser (companion side), pinned to firmware/core/capture/pcap_writer.cpp.
//
// 24-byte global header: magic u32 (0xA1B2C3D4), version u16 major/minor, thiszone i32, sigfigs u32,
// snaplen u32, linktype u32. Then records: ts_sec u32, ts_usec u32, incl_len u32, orig_len u32,
// data[incl_len]. The firmware writes little-endian; a big-endian file (magic 0xD4C3B2A1) is also
// accepted so a capture written by other tooling still parses. Validation guards a truncated pull.

const MAGIC_LE = 0xa1b2c3d4;
const MAGIC_BE = 0xd4c3b2a1;

export function parsePcap(bytes) {
  if (bytes.length < 24) throw new Error('pcap: short global header');
  const dv = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
  const magic = dv.getUint32(0, true);
  const little = magic === MAGIC_LE;
  const big = magic === MAGIC_BE;
  if (!little && !big) throw new Error('pcap: bad magic 0x' + magic.toString(16));
  const le = little; // DataView endian flag
  const u32 = (o) => dv.getUint32(o, le);
  const u16 = (o) => dv.getUint16(o, le);

  const header = {
    endian: little ? 'le' : 'be',
    versionMajor: u16(4),
    versionMinor: u16(6),
    snaplen: u32(16),
    linktype: u32(20),
  };

  const records = [];
  let off = 24;
  while (off < bytes.length) {
    if (off + 16 > bytes.length) throw new Error('pcap: truncated record header');
    const tsSec = u32(off);
    const tsUsec = u32(off + 4);
    const inclLen = u32(off + 8);
    // orig_len at off + 12 is not needed for a faithful save/parse.
    off += 16;
    if (off + inclLen > bytes.length) throw new Error('pcap: truncated record body');
    records.push({ tsSec, tsUsec, data: bytes.subarray(off, off + inclLen) });
    off += inclLen;
  }
  return { ...header, records };
}
