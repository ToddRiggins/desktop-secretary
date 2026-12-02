#include "core/layout_math.h"

#include <algorithm>
#include <cmath>

CardResizeOutput ComputeCardResize(const CardResizeInput& input) {
    int new_w = input.card_w;
    int new_h = input.card_h;
    if (input.left) new_w = input.card_w - input.dx;
    if (input.right) new_w = input.card_w + input.dx;
    if (input.top) new_h = input.card_h - input.dy;
    if (input.bottom) new_h = input.card_h + input.dy;
    new_w = std::clamp(new_w, input.min_w, input.max_w);
    new_h = std::clamp(new_h, input.min_h, input.max_h);

    CardResizeOutput output;
    output.card_w = new_w;
    output.card_h = new_h;
    output.window_width = static_cast<int>(
        std::lround(static_cast<double>(new_w + input.shadow * 2) * input.scale));
    output.window_height = static_cast<int>(
        std::lround(static_cast<double>(new_h + input.shadow * 2) * input.scale));
    output.window_left = input.left ? input.window_left + input.window_width - output.window_width
                                    : input.window_left;
    output.window_top = input.top ? input.window_top + input.window_height - output.window_height
                                  : input.window_top;
    return output;
}
