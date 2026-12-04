/* Minimal stand-in for rtps/rtps.h so mros2.h can be compiled on the host. */
#pragma once
#include <array>
#include <cstdint>
#include "rtps/common/types.h"

namespace rtps {
class Participant;
class Reader;
class Writer;
class ReaderCacheChange;
}  // namespace rtps
