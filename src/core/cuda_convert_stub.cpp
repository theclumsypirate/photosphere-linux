// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Photosphere contributors
#include "core/cuda_convert.hpp"

namespace ps {

bool cudaAvailable() { return false; }

bool cudaBgrToRgb(const cv::Mat&, cv::Mat&) { return false; }

} // namespace ps
