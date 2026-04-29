#pragma once

// 由 meow_template_builder.py 自动生成（Goertzel 频带 + 模板匹配）
static const int MEOW_FEATURE_DIM = 6;
static const int MEOW_TEMPLATE_COUNT = 4;
static const float MEOW_TEMPLATES[MEOW_TEMPLATE_COUNT][MEOW_FEATURE_DIM] = {
  {0.000473f, 1.000000f, 0.000463f, 0.000645f, 0.000018f, 0.000002f},
  {0.020889f, 0.000087f, 0.027371f, 0.998762f, 0.035905f, 0.000206f},
  {0.006984f, 0.013289f, 0.999886f, 0.001667f, 0.000123f, 0.000063f},
  {0.006907f, 0.012356f, 0.923529f, 0.383266f, 0.000215f, 0.000735f}
};
static const float MEOW_THRESHOLD = 0.850000f;
