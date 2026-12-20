#pragma once

#include <algorithm>

namespace ui {
inline float toastAspectScale(float aspect) {
    return std::min(1.f, (16.f / 9.f) / aspect);
}

inline float defaultToastWidth(float menuWidth, float aspect, bool menuInPixels) {
    const float scale = toastAspectScale(aspect);
    const float menuScale = menuInPixels ? 1.f : scale;
    return std::max(0.20f * scale, std::min(0.34f * scale, menuWidth * 1.2f * menuScale));
}

inline float defaultToastPadding(float padding, float aspect) {
    return padding * toastAspectScale(aspect);
}
}  // namespace ui
