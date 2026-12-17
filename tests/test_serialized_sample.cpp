/* Publisher::publish() serializes a message larger than its 100-byte inline
 * buffer into an mros2::SerializedSample, which the writer reads in
 * fragments. embeddedRTPS takes the first fragment's size as the nominal size
 * and rejects a larger one later, so every fragment but the last must have
 * the full fragment size, and the fragments together must be the CDR stream
 * the reader decodes. The buffer comes from std::malloc(), which returns
 * nullptr on every target (::operator new(std::nothrow) aborts on ESP-IDF
 * built without exceptions): when that fails the sample is empty and
 * publish() returns false. */

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <new>
#include <cstring>
#include <string>
#include <vector>

namespace message_traits
{
template <class T>
struct TypeName
{
  static const char *value();
};
} // namespace message_traits

// The sample allocates through these, so the test can make an allocation fail
// and check that every block is freed.
std::atomic<bool> failAllocation{false};
std::atomic<int> liveBlocks{0};

void *testMalloc(std::size_t size)
{
  if (failAllocation.load()) {
    return nullptr;
  }
  void *const memory = std::malloc(size);
  if (memory != nullptr) {
    ++liveBlocks;
  }
  return memory;
}

void testFree(void *memory)
{
  if (memory != nullptr) {
    --liveBlocks;
  }
  std::free(memory);
}

#define MROS2_SERIALIZED_SAMPLE_MALLOC testMalloc
#define MROS2_SERIALIZED_SAMPLE_FREE testFree
#include "mros2/serialized_sample.h"
#include "sensor_msgs/msg/image.hpp"
#include "std_msgs/msg/header.hpp"

namespace
{

int total = 0;
int failed = 0;

void check(bool condition, const char *label)
{
  ++total;
  if (!condition) {
    ++failed;
  }
  std::printf("[%s] %s\n", condition ? "PASS" : "FAIL", label);
}

constexpr uint32_t kInlineBufferSize = 100;  // Publisher::publish
constexpr uint32_t kFragmentSize = 1024;     // MROS2_FRAGMENT_BUFFER_SIZE

struct Stream
{
  std::vector<uint8_t> bytes;
  bool nonFinalFragmentsFull = true;
  std::size_t fragments = 0;
};

// Serializes as publish() does and reads the sample back as the writer
// does, after a RESET.
template <class T>
Stream collect(T message, uint32_t fragmentSize)
{
  Stream result;
  mros2::SerializedSample sample =
      mros2::SerializedSample::serialize(message, message.calcTotalSize());
  if (!sample.valid()) {
    return result;
  }
  mros2::SerializedSample writerCopy = sample; // the writer's callback copy
  writerCopy.rewind();
  uint32_t previous = 0;
  for (;;) {
    const auto fragment = writerCopy.nextFragment(fragmentSize);
    if (fragment.second == 0) {
      break;
    }
    if (result.fragments > 0 && previous != fragmentSize) {
      result.nonFinalFragmentsFull = false;
    }
    result.bytes.insert(result.bytes.end(), fragment.first,
                        fragment.first + fragment.second);
    previous = fragment.second;
    ++result.fragments;
  }
  return result;
}

template <class T>
bool decode(const Stream &stream, T &message)
{
  // The reader strips the 4-byte encapsulation header.
  return stream.bytes.size() > 4 && stream.bytes[1] == 1 &&
         message.copyFromBuf(stream.bytes.data() + 4,
                             static_cast<uint32_t>(stream.bytes.size() - 4));
}

void testImageFieldBoundary()
{
  // Field boundaries fall 3 bytes short of 1024 here: serializing field by
  // field into 1024-byte buffers gave a 1021-byte first fragment.
  sensor_msgs::msg::Image image;
  image.sec = 1;
  image.nanosec = 2;
  image.frame_id = std::string(1004, 'f');
  image.height = 10;
  image.width = 200;
  image.encoding = "mono8";
  image.is_bigendian = 0;
  image.step = 200;
  image.data.resize(2000);
  for (std::size_t i = 0; i < image.data.size(); ++i) {
    image.data[i] = static_cast<uint8_t>(i * 7);
  }

  const Stream stream = collect(image, kFragmentSize);
  check(stream.fragments >= 3, "Image: sent in three or more fragments");
  check(stream.nonFinalFragmentsFull,
        "Image: every fragment but the last is 1024 bytes");
  check(stream.bytes.size() == image.calcTotalSize(),
        "Image: fragments add up to the announced sample size");

  sensor_msgs::msg::Image received;
  check(decode(stream, received) && received.frame_id == image.frame_id &&
            received.encoding == image.encoding &&
            received.height == image.height && received.width == image.width &&
            received.step == image.step && received.data == image.data,
        "Image: the reader decodes the original message");
}

std_msgs::msg::Header makeHeader(std::size_t frameIdLength)
{
  std_msgs::msg::Header header;
  header.sec = 12;
  header.nanosec = 34;
  header.frame_id.clear();
  for (std::size_t i = 0; i < frameIdLength; ++i) {
    header.frame_id.push_back(static_cast<char>('a' + i % 26));
  }
  return header;
}

void testHeaderBelowInlineThreshold()
{
  // 80 characters: 4 + 12 + 81 = 97 bytes, padded to 100, sent inline.
  std_msgs::msg::Header header = makeHeader(80);
  check(header.calcTotalSize() <= kInlineBufferSize,
        "Header 80: fits the inline buffer");
  uint8_t buffer[kInlineBufferSize] = {};
  buffer[1] = 1;
  header.copyToBuf(buffer + 4);
  header.memAlign(buffer + 4);
  const uint32_t size = header.getTotalSize() + 4;
  std_msgs::msg::Header received;
  check(received.copyFromBuf(buffer + 4, size - 4) &&
            received.frame_id == header.frame_id && received.sec == 12 &&
            received.nanosec == 34,
        "Header 80: the reader gets the original frame_id");
}

void testHeaderAboveInlineThreshold()
{
  // 84 characters: 104 bytes, over the inline buffer, sent in fragments.
  std_msgs::msg::Header header = makeHeader(84);
  check(header.calcTotalSize() == 104 &&
            header.calcTotalSize() > kInlineBufferSize,
        "Header 84: 104 bytes, sent in fragments");

  const Stream one = collect(header, kFragmentSize);
  std_msgs::msg::Header received;
  check(one.bytes.size() == header.calcTotalSize() && decode(one, received) &&
            received.frame_id == header.frame_id && received.sec == 12 &&
            received.nanosec == 34,
        "Header 84: the reader gets the original frame_id");

  // Small fragments split frame_id and the fields before it.
  const Stream many = collect(header, 8);
  std_msgs::msg::Header split;
  check(many.fragments > 1 && many.nonFinalFragmentsFull &&
            many.bytes == one.bytes && decode(many, split) &&
            split.frame_id == header.frame_id,
        "Header 84: same stream when split into 8-byte fragments");
}

void testAllocationFailure()
{
  sensor_msgs::msg::Image image;
  image.frame_id = "camera";
  image.encoding = "mono8";
  image.data.resize(4000);
  failAllocation = true;
  mros2::SerializedSample sample =
      mros2::SerializedSample::serialize(image, image.calcTotalSize());
  failAllocation = false;
  check(!sample.valid() && sample.size() == 0 &&
            sample.nextFragment(kFragmentSize).second == 0,
        "allocation failure: empty sample, which publish() reports as false");

  mros2::SerializedSample retry =
      mros2::SerializedSample::serialize(image, image.calcTotalSize());
  check(retry.valid() && retry.size() == image.calcTotalSize(),
        "allocation failure: the next publish allocates normally");
}

void testSizeMismatchRejected()
{
  std_msgs::msg::Header header = makeHeader(84);
  mros2::SerializedSample sample = mros2::SerializedSample::serialize(
      header, header.calcTotalSize() + 4);
  check(!sample.valid(),
        "a message that does not fill the announced size is not published");
}

void testRetransmissionRereads()
{
  // A reliable writer reads the sample again for a retransmission.
  std_msgs::msg::Header header = makeHeader(300);
  mros2::SerializedSample sample =
      mros2::SerializedSample::serialize(header, header.calcTotalSize());
  std::vector<uint8_t> first;
  std::vector<uint8_t> second;
  for (std::vector<uint8_t> *read : {&first, &second}) {
    sample.rewind();
    for (auto f = sample.nextFragment(64); f.second != 0;
         f = sample.nextFragment(64)) {
      read->insert(read->end(), f.first, f.first + f.second);
    }
  }
  check(sample.valid() && first.size() == header.calcTotalSize() &&
            first == second,
        "after RESET the writer reads the same stream again");
}

} // namespace

void testCopiesShareOneBlock()
{
  sensor_msgs::msg::Image image;
  image.frame_id = "camera";
  image.encoding = "mono8";
  image.data.resize(2000);
  const int before = liveBlocks.load();
  {
    mros2::SerializedSample sample =
        mros2::SerializedSample::serialize(image, image.calcTotalSize());
    mros2::SerializedSample copy = sample;
    mros2::SerializedSample assigned;
    assigned = copy;
    check(sample.valid() && liveBlocks.load() == before + 1 &&
              copy.data() == sample.data() && assigned.data() == sample.data(),
          "copies share one allocated block");
  }
  check(liveBlocks.load() == before,
        "the block is freed when the last copy goes away");
}

void testAllocationSizeCannotWrap()
{
  // On a 32-bit target such as the ESP32, size_t has 32 bits, so the block
  // header plus a size near UINT32_MAX would wrap around to a small request.
  constexpr std::size_t header = 12;
  check(mros2::detail::allocationFits<uint32_t>(header, UINT32_MAX - header),
        "32-bit size_t: the largest size that fits after the header is accepted");
  check(!mros2::detail::allocationFits<uint32_t>(header, UINT32_MAX - header + 1),
        "32-bit size_t: one byte more is rejected instead of wrapping");
  check(!mros2::detail::allocationFits<uint32_t>(header, UINT32_MAX),
        "32-bit size_t: UINT32_MAX is rejected");
  check(mros2::detail::allocationFits<uint64_t>(header, UINT32_MAX),
        "64-bit size_t: every 32-bit size fits");
}

int main()
{
  testImageFieldBoundary();
  testHeaderBelowInlineThreshold();
  testHeaderAboveInlineThreshold();
  testAllocationFailure();
  testSizeMismatchRejected();
  testRetransmissionRereads();
  testCopiesShareOneBlock();
  testAllocationSizeCannotWrap();
  check(liveBlocks.load() == 0, "every allocated block is freed");
  std::printf("%d/%d passed\n", total - failed, total);
  return failed == 0 ? 0 : 1;
}
