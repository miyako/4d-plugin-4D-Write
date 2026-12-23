// Shared by the Skia files of typography/, render/ and editor/.
#pragma once
#include "Typography.h"
#include "include/core/SkFont.h"
#include "include/core/SkFontMgr.h"
#include "include/core/SkTypeface.h"

namespace wr {
struct Face { SkFont font; };
sk_sp<SkFontMgr> fontManager();
}
