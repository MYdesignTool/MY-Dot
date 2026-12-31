#include "mydot/render.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <string_view>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#include <psapi.h>
#endif

namespace {
struct Case {
    const char* name;
    int width, height, spacing, diameter;
};
constexpr Case scenes[] = {
    {"1080p-sparse", 1920, 1080, 32, 16},
    {"1080p-dense", 1920, 1080, 6, 3},
    {"4k-sparse", 3840, 2160, 32, 16},
    {"4k-dense", 3840, 2160, 6, 3}
};

// This is a process lifetime high-water mark. Start a fresh process per
// named case to get an independent peak including the output buffer.
std::uint64_t peakWorkingSet() {
#ifdef _WIN32
    PROCESS_MEMORY_COUNTERS counters{};
    if (K32GetProcessMemoryInfo(GetCurrentProcess(), &counters, sizeof counters))
        return counters.PeakWorkingSetSize;
#endif
    return 0;
}

bool measure(const Case& scene) {
    mydot::Params p;
    p.mask = mydot::Mask::None;
    p.size = scene.diameter;
    p.spacingX = p.spacingY = scene.spacing;
    p.centerX = p.centerY = scene.spacing / 2.0;
    std::vector<std::uint8_t> data(4ULL * scene.width * scene.height);
    mydot::Output output{data.data(), scene.width, scene.height, scene.width * 4};
    using Clock = std::chrono::steady_clock;
    std::array<double, 5> warm{};
    double first = 0;
    for (int i = -1; i < static_cast<int>(warm.size()); ++i) {
        const auto t0 = Clock::now();
        const auto status = mydot::render(p, {}, output);
        const std::chrono::duration<double, std::milli> elapsed = Clock::now() - t0;
        if (status != mydot::Status::Ok) return false;
        if (i < 0) first = elapsed.count();
        else warm[i] = elapsed.count();
    }
    std::sort(warm.begin(), warm.end());
    std::uint64_t alpha = 0;
    for (std::size_t i = 0; i < data.size(); i += 4) alpha += data[i];
    const double coverage = double(alpha) / (255.0 * scene.width * scene.height);
    // Circle coverage with diameter equal to half the pitch is pi/16.
    if (coverage < 0.15 || coverage > 0.25) return false;
    const auto peak = peakWorkingSet();
    std::cout << std::fixed << std::setprecision(3)
              << scene.name << ',' << scene.width << ',' << scene.height
              << ",8,circle,none," << scene.spacing << ',' << scene.diameter
              << ',' << 1e6 / (scene.spacing * scene.spacing)
              << ',' << coverage << ',' << first << ',' << warm.size()
              << ',' << warm[warm.size()/2] << ',';
    if (peak) std::cout << peak;
    else std::cout << "NA";
    std::cout << '\n';
    return true;
}
} // namespace

int main(int argc, char** argv) {
    std::cout << "case,width,height,bpc,shape,mask,spacing_px,diameter_px,dots_per_Mpx,"
                 "coverage,first_ms,warm_frames,median_ms,process_peak_working_set_bytes\n";
    bool selected = false;
    for (const auto& scene : scenes) {
        if (argc > 2 || (argc == 2 && std::string_view(argv[1]) != scene.name)) continue;
        selected = true;
        if (!measure(scene)) {
            std::cerr << "Render or coverage check failed for " << scene.name << '\n';
            return 1;
        }
    }
    if (!selected) {
        std::cerr << "Choose 1080p-sparse, 1080p-dense, 4k-sparse or 4k-dense.\n";
        return 2;
    }
}
