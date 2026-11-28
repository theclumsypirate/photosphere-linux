// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Photosphere contributors
// The kernel layout follows the packed-channel conversion ideas from
// nvImageCodec (Apache-2.0), but this implementation is original code.

#include "core/cuda_convert.hpp"

#include <cuda_runtime.h>

namespace ps {
namespace {

__global__ void bgrToRgbKernel(const uchar3* input, uchar3* output, int count) {
    const int index = blockIdx.x * blockDim.x + threadIdx.x;
    if (index >= count) return;
    const uchar3 pixel = input[index];
    output[index] = make_uchar3(pixel.z, pixel.y, pixel.x);
}

} // namespace

bool cudaAvailable() {
    int devices = 0;
    return cudaGetDeviceCount(&devices) == cudaSuccess && devices > 0;
}

bool cudaBgrToRgb(const cv::Mat& bgr, cv::Mat& rgb) {
    if (!cudaAvailable()) return false;
    if (bgr.empty() || bgr.type() != CV_8UC3 || !bgr.isContinuous()) return false;

    const size_t pixels = static_cast<size_t>(bgr.cols) * bgr.rows;
    const size_t bytes = pixels * sizeof(uchar3);
    uchar3* deviceIn = nullptr;
    uchar3* deviceOut = nullptr;
    if (cudaMalloc(&deviceIn, bytes) != cudaSuccess) return false;
    if (cudaMalloc(&deviceOut, bytes) != cudaSuccess) {
        cudaFree(deviceIn);
        return false;
    }
    if (cudaMemcpy(deviceIn, bgr.data, bytes, cudaMemcpyHostToDevice) != cudaSuccess) {
        cudaFree(deviceIn);
        cudaFree(deviceOut);
        return false;
    }

    const int threads = 256;
    const int blocks = static_cast<int>((pixels + threads - 1) / threads);
    bgrToRgbKernel<<<blocks, threads>>>(deviceIn, deviceOut,
                                        static_cast<int>(pixels));

    rgb.create(bgr.size(), CV_8UC3);
    const bool copied = cudaMemcpy(rgb.data, deviceOut, bytes,
                                   cudaMemcpyDeviceToHost) == cudaSuccess;
    cudaFree(deviceIn);
    cudaFree(deviceOut);
    return copied;
}

} // namespace ps
