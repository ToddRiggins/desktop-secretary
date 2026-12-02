#pragma once

struct CardResizeInput {
    int card_w = 0;
    int card_h = 0;
    int window_left = 0;
    int window_top = 0;
    int window_width = 0;
    int window_height = 0;
    int dx = 0;
    int dy = 0;
    bool left = false;
    bool right = false;
    bool top = false;
    bool bottom = false;
    int min_w = 0;
    int min_h = 0;
    int max_w = 0;
    int max_h = 0;
    int shadow = 0;
    double scale = 1.0;
};

struct CardResizeOutput {
    int card_w = 0;
    int card_h = 0;
    int window_left = 0;
    int window_top = 0;
    int window_width = 0;
    int window_height = 0;
};

CardResizeOutput ComputeCardResize(const CardResizeInput& input);
