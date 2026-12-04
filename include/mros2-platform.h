/* platform dependent procedure for mros2-posix
 * Copyright (c) 2026 mROS-base
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

#ifndef MROS2_POSIX_PLATFORM_H
#define MROS2_POSIX_PLATFORM_H

#include <stdint.h>
#include <stdio.h>

#include "cmsis_os.h"
#include "netif.h"
#include "netif_posix_add.h"

#define MROS2_PLATFORM_NAME "mros2-posix"
#define TARGET_NAME "POSIX"

/* convert TARGET_NAME to put into message */
#ifndef quote
#define quote(x) std::string(q(x))
#define q(x) #x
#endif

extern "C" int mros2_setIPAddrRTPS(uint32_t ipaddr);

/*
 *  Setup the network I/F, start the kernel and hand the IP address to RTPS.
 *  Returns 1 on success, 0 on failure.
 */
inline int mros2_platform_network_connect(void)
{
  if (netif_posix_add(NETIF_IPADDR, NETIF_NETMASK) != 0) {
    return 0;
  }
  osKernelStart();

  /* RTPS expects the first octet in the lowest byte */
  unsigned int octet[4];
  if (sscanf(NETIF_IPADDR, "%u.%u.%u.%u", &octet[0], &octet[1], &octet[2], &octet[3]) != 4) {
    return 0;
  }
  uint32_t ipaddr = 0;
  for (int i = 0; i < 4; i++) {
    if (octet[i] > 255) {
      return 0;
    }
    ipaddr |= static_cast<uint32_t>(octet[i]) << (i * 8);
  }
  return mros2_setIPAddrRTPS(ipaddr);
}

#endif /* MROS2_POSIX_PLATFORM_H */
