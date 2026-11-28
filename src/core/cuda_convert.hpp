// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Photosphere contributors
#pragma once

#include <opencv2/core.hpp>

namespace ps {

// Returns true when a usable CUDA device and runtime are present.
bool cudaAvailable();

// Converts a contiguous CV_8UC3 BGR image to RGB on the GPU.
// Returns false when CUDA is unavailable or the input is not supported;
// callers must fall back to OpenCV.
bool cudaBgrToRgb(const cv::Mat& bgr, cv::Mat& rgb);

} // namespace ps
