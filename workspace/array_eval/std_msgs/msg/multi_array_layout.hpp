#ifndef _STD_MSGS_MSG_MULTIARRAYLAYOUT_H
#define _STD_MSGS_MSG_MULTIARRAYLAYOUT_H

#include "mros2/cdr.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

#include "std_msgs/msg/multi_array_dimension.hpp"

namespace std_msgs
{
namespace msg
{
class MultiArrayLayout
{
public:
  uint32_t cntPub = 0;
  uint32_t cntSub = 0;
  uint32_t idxSerialized = 0;

  typedef std::pair<bool, uint32_t> FragCopyReturnType;

  std::string getTypeName() { return type_name; }

  std::vector<std_msgs::msg::MultiArrayDimension> dim;
  uint32_t data_offset{};

  // ---- CDR body (the part after the 4-octet encapsulation header)
  void encode(mros2::cdr::Writer &w_) const
  {
    w_.putCount(dim.size());
    for (const auto &e : dim) { e.encode(w_); }
    w_.put(data_offset);
  }

  bool decode(mros2::cdr::Reader &r_)
  {
    {
      uint32_t n = 0;
      if (!r_.getCount(n, 1)) return false;
      dim.assign(n, std_msgs::msg::MultiArrayDimension{});
      for (auto &e : dim) { if (!e.decode(r_)) return false; }
    }
    if (!r_.get(data_offset)) return false;
    return r_.ok();
  }

  // ---- the interface mros2.cpp uses
  uint32_t calcRawTotalSize() const
  {
    mros2::cdr::Writer w_(nullptr, UINT32_MAX);
    encode(w_);
    return w_.size();
  }

  uint32_t calcTotalSize() const
  {
    uint32_t tmp = 4 + calcRawTotalSize();         // encapsulation header
    tmp += (0 == (tmp % 4) ? 0 : (4 - (tmp % 4))); // padding
    return tmp;
  }

  // Unbounded: the caller sized the buffer with calcTotalSize().
  uint32_t copyToBuf(uint8_t *addrPtr)
  {
    mros2::cdr::Writer w_(addrPtr, UINT32_MAX);
    encode(w_);
    cntPub = w_.size();
    return cntPub;
  }

  void memAlign(uint8_t *addrPtr)
  {
    while (cntPub % 4 != 0) {
      addrPtr[cntPub++] = 0;
    }
  }

  uint32_t getTotalSize()
  {
    const uint32_t tmp = cntPub;
    cntPub = 0;
    return tmp;
  }

  uint32_t getPubCnt() { return cntPub; }

  void resetCount()
  {
    cntPub = 0;
    cntSub = 0;
    idxSerialized = 0;
    m_frag.clear();
  }

  // One chunk of the CDR body per call; the body is serialized once, at the
  // first chunk (cntPub == 0).
  FragCopyReturnType copyToFragBuf(uint8_t *addrPtr, uint32_t size)
  {
    if (cntPub == 0) {
      m_frag.assign(calcRawTotalSize(), 0);
      mros2::cdr::Writer w_(m_frag.data(), static_cast<uint32_t>(m_frag.size()));
      encode(w_);
    }
    const uint32_t left = static_cast<uint32_t>(m_frag.size()) - cntPub;
    const uint32_t n = std::min(left, size);
    if (n > 0) {
      std::memcpy(addrPtr, m_frag.data() + cntPub, n);
      cntPub += n;
    }
    return {cntPub >= m_frag.size(), n};
  }

  bool copyFromBuf(const uint8_t *addrPtr, uint32_t availableBytes)
  {
    MultiArrayLayout decoded;
    mros2::cdr::Reader r_(addrPtr, availableBytes);
    if (!decoded.decode(r_)) {
      return false;
    }
    decoded.cntSub = availableBytes;
    *this = std::move(decoded);
    return true;
  }

  bool validateFromBuf(const uint8_t *addrPtr, uint32_t availableBytes) const
  {
    MultiArrayLayout decoded;
    mros2::cdr::Reader r_(addrPtr, availableBytes);
    return decoded.decode(r_);
  }

private:
  std::vector<uint8_t> m_frag;
  std::string type_name = "std_msgs::msg::dds_::MultiArrayLayout";
};
} // namespace msg
} // namespace std_msgs

namespace message_traits
{
template<>
struct TypeName<std_msgs::msg::MultiArrayLayout*> {
  static const char* value()
  {
    return "std_msgs::msg::dds_::MultiArrayLayout_";
  }
};
}

#endif