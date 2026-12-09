/* Host-side tests: ACKNACK and GAP SequenceNumberSets up to the 256-bit
 * limit RTPS permits are accepted on the wire; larger sets are rejected. */

#include "rtps/messages/MessageTypes.h"

#include <cstdio>
#include <vector>

namespace {

int total = 0;
int failed = 0;

void check(bool condition, const char *label) {
  ++total;
  if (condition) {
    std::printf("[PASS] %s\n", label);
  } else {
    ++failed;
    std::printf("[FAIL] %s\n", label);
  }
}

void putLe16(std::vector<uint8_t> &out, uint16_t value) {
  out.push_back(static_cast<uint8_t>(value));
  out.push_back(static_cast<uint8_t>(value >> 8));
}

void putLe32(std::vector<uint8_t> &out, uint32_t value) {
  for (int shift = 0; shift < 32; shift += 8) {
    out.push_back(static_cast<uint8_t>(value >> shift));
  }
}

void putEntityIds(std::vector<uint8_t> &out) {
  const uint8_t ids[8] = {0, 0, 1, 0x07, 0, 0, 2, 0x02};
  out.insert(out.end(), ids, ids + 8);
}

// Bitmap with every bit set, sized for numBits (or a forged word count).
void putBitmap(std::vector<uint8_t> &out, uint32_t words) {
  for (uint32_t word = 0; word < words; ++word) {
    putLe32(out, UINT32_MAX);
  }
}

std::vector<uint8_t> ackNack(uint32_t numBits) {
  std::vector<uint8_t> out;
  out.push_back(static_cast<uint8_t>(rtps::SubmessageKind::ACKNACK));
  out.push_back(rtps::FLAG_LITTLE_ENDIAN);
  putLe16(out, 0); // patched below
  putEntityIds(out);
  putLe32(out, 0);  // base.high
  putLe32(out, 10); // base.low
  putLe32(out, numBits);
  putBitmap(out, (numBits + 31) / 32);
  putLe32(out, 1); // count
  const uint16_t body = static_cast<uint16_t>(out.size() - 4);
  out[2] = static_cast<uint8_t>(body);
  out[3] = static_cast<uint8_t>(body >> 8);
  return out;
}

std::vector<uint8_t> gap(uint32_t numBits) {
  std::vector<uint8_t> out;
  out.push_back(static_cast<uint8_t>(rtps::SubmessageKind::GAP));
  out.push_back(rtps::FLAG_LITTLE_ENDIAN);
  putLe16(out, 0);
  putEntityIds(out);
  putLe32(out, 0);  // gapStart.high
  putLe32(out, 5);  // gapStart.low
  putLe32(out, 0);  // gapList.base.high
  putLe32(out, 10); // gapList.base.low
  putLe32(out, numBits);
  putBitmap(out, (numBits + 31) / 32);
  const uint16_t body = static_cast<uint16_t>(out.size() - 4);
  out[2] = static_cast<uint8_t>(body);
  out[3] = static_cast<uint8_t>(body >> 8);
  return out;
}

bool parseAckNack(const std::vector<uint8_t> &bytes,
                  rtps::SubmessageAckNack &msg) {
  rtps::MessageProcessingInfo info(bytes.data(),
                                   static_cast<rtps::DataSize_t>(bytes.size()));
  return rtps::deserializeMessage(info, msg);
}

bool parseGap(const std::vector<uint8_t> &bytes, rtps::SubmessageGap &msg) {
  rtps::MessageProcessingInfo info(bytes.data(),
                                   static_cast<rtps::DataSize_t>(bytes.size()));
  return rtps::deserializeMessage(info, msg);
}

}  // namespace

int main() {
  rtps::SubmessageAckNack ack{};
  check(parseAckNack(ackNack(40), ack) && ack.readerSNState.numBits == 40 &&
            ack.readerSNState.isSet(39),
        "ACKNACK requesting 40 samples is accepted");
  check(parseAckNack(ackNack(256), ack) &&
            ack.readerSNState.numBits == 256 && ack.readerSNState.isSet(255),
        "ACKNACK with a full 256-bit set is accepted");
  check(!parseAckNack(ackNack(257), ack),
        "ACKNACK beyond 256 bits is rejected");

  rtps::SubmessageGap gapMsg{};
  check(parseGap(gap(256), gapMsg) && gapMsg.gapList.numBits == 256 &&
            gapMsg.gapList.isSet(255),
        "GAP with a full 256-bit set is accepted");
  check(parseGap(gap(33), gapMsg) && gapMsg.gapList.isSet(32),
        "GAP with 33 bits is accepted");
  check(!parseGap(gap(257), gapMsg), "GAP beyond 256 bits is rejected");

  rtps::SequenceNumberSet set;
  set.numBits = 40;
  set.bitMap[1] = uint32_t{1} << 31; // bit 32
  check(set.isSet(32) && !set.isSet(0) && !set.isSet(rtps::SNS_NUM_BITS),
        "bits past the first word are addressable");

  std::printf("SequenceNumberSet wire: %d/%d passed\n", total - failed,
              total);
  return failed == 0 ? 0 : 1;
}
