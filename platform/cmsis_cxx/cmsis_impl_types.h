/* Copyright (c) 2026 mROS-base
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

/*
 * Replaces cmsis-posix/public/include/cmsis_impl_types.h for the C++ sources
 * of the application: it is force-included (-include) and has the same
 * include guard, so the original is skipped. (An include path entry would not
 * do: cmsis-posix includes the file with quotes from its own directory.)
 *
 * The cmsis-posix header defines `false` and `true` as macros (0U and
 * !false). In C++ they are keywords, and the macros break the C++20 standard
 * headers, e.g. GCC 15's <optional> and <format> pulled in by <chrono>.
 * The C library cmsis-posix itself still uses the original header.
 */
#ifndef _CMSIS_TYPES_H_
#define _CMSIS_TYPES_H_

#include <stdint.h>
#include <assert.h>
typedef unsigned int bool_t;
#define Inline static inline
#ifndef __cplusplus
#define false 0U
#define true (!false)
#endif

#endif /* _CMSIS_TYPES_H_ */
