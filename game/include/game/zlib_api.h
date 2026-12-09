// SPDX-License-Identifier: MIT
// The vendored zlib (game/include/game/zlib/, see README there) with every symbol prefixed `z_`: include THIS, not <zlib.h>.
#pragma once
#ifndef Z_PREFIX
#define Z_PREFIX 1
#endif
// libz on the Switch also defines the (already z_-named) global z_errmsg: give ours another name in every translation unit
#define z_errmsg ffpr_z_errmsg
#include "game/zlib/zlib.h"
