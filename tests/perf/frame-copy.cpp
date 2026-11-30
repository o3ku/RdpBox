// Standalone calibration of the full-copy path, not a FreeRDP/GUI benchmark.
#include "common/rdp/FrameBufferMemory.h"
#include "common/rdp/RdpFrameDelivery.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstring>
#include <iostream>

bool measure(int width, int height)
{
    using namespace rdp::session_view;
    using Clock = std::chrono::steady_clock;
    const int stride = width * 4;
    const std::size_t bytes = static_cast<std::size_t>(stride) * height;
    std::vector<std::uint8_t> source(bytes, 0x5a);
    FrameBuffer pending, displayed;
    FrameBufferMemory::resize(pending, width, height, stride, bytes);
    FrameBufferMemory::resize(displayed, width, height, stride, bytes);
    FrameGateState gate;
    FrameArrivalDecision decision;
    std::uint64_t lastSeen = 0;
    constexpr int warmup = 10;
    std::array<double, 100> samples{};
    for (int i = 0; i < warmup + static_cast<int>(samples.size()); ++i) {
        source[i] = static_cast<std::uint8_t>(i);
        const auto start = Clock::now();
        std::memcpy(pending.pixels.data(), source.data(), bytes);
        const bool consumed = consumeFrame(pending, i + 1, lastSeen, displayed, gate, decision);
        const auto stop = Clock::now();
        if (!consumed || !decision.renderFrame || displayed.pixels[i] != source[i])
            return false;
        if (i >= warmup)
            samples[i - warmup] = std::chrono::duration<double, std::micro>(stop - start).count();
    }
    if (displayed.pixels != source)
        return false;
    std::sort(samples.begin(), samples.end());
    std::cout << width << ',' << height << ',' << bytes << ','
              << displayed.pixels.capacity() + pending.pixels.capacity() << ','
              << (samples[49] + samples[50]) / 2 << ',' << samples[94] << '\n';
    return true;
}

int main()
{
    std::cout << "width,height,copy_bytes_per_frame,app_buffer_capacity_bytes,p50_us,p95_us\n";
    return measure(1920, 1080) && measure(2560, 1440) && measure(3840, 2160) ? 0 : 1;
}
