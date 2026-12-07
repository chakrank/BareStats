#pragma once

#include "metrics.h"
#include <string>

namespace BareStats {

class NvmlCollector {
public:
    explicit NvmlCollector(const char* customDllPath = nullptr);
    ~NvmlCollector();

    bool IsAvailable() const { return isAvailable_; }
    bool Collect(GpuMetrics& metrics, uint32_t deviceIndex = 0);
    bool Recover();
    void Shutdown();
    bool LoadNvml(const char* customDllPath = nullptr);

    // Function pointer types
    typedef int (*nvmlInit_t)();
    typedef int (*nvmlShutdown_t)();
    typedef int (*nvmlDeviceGetCount_t)(unsigned int*);
    typedef int (*nvmlDeviceGetHandleByIndex_t)(unsigned int, void**);
    typedef int (*nvmlDeviceGetName_t)(void*, char*, unsigned int);
    typedef int (*nvmlDeviceGetUtilizationRates_t)(void*, void*);
    typedef int (*nvmlDeviceGetMemoryInfo_t)(void*, void*);
    typedef int (*nvmlDeviceGetMemoryInfo_v2_t)(void*, void*);
    typedef int (*nvmlDeviceGetTemperature_t)(void*, int, unsigned int*);
    typedef int (*nvmlDeviceGetPowerUsage_t)(void*, unsigned int*);
    typedef int (*nvmlDeviceGetFanSpeed_t)(void*, unsigned int*);
    typedef int (*nvmlDeviceGetFanSpeed_v2_t)(void*, unsigned int, unsigned int*);
    typedef int (*nvmlDeviceGetEnforcedPowerLimit_t)(void*, unsigned int*);
    typedef int (*nvmlDeviceGetPowerManagementLimit_t)(void*, unsigned int*);
    typedef int (*nvmlDeviceGetTemperatureThreshold_t)(void*, int, unsigned int*);

private:
    void* nvmlDll_ = nullptr;
    std::string customDllPath_;
    bool isAvailable_ = false;
    void* deviceHandle_ = nullptr;
    uint32_t activeDeviceIndex_ = 0xFFFFFFFF;

    nvmlInit_t fnNvmlInit_ = nullptr;
    nvmlShutdown_t fnNvmlShutdown_ = nullptr;
    nvmlDeviceGetCount_t fnNvmlDeviceGetCount_ = nullptr;
    nvmlDeviceGetHandleByIndex_t fnNvmlDeviceGetHandleByIndex_ = nullptr;
    nvmlDeviceGetName_t fnNvmlDeviceGetName_ = nullptr;
    nvmlDeviceGetUtilizationRates_t fnNvmlDeviceGetUtilizationRates_ = nullptr;
    nvmlDeviceGetMemoryInfo_t fnNvmlDeviceGetMemoryInfo_ = nullptr;
    nvmlDeviceGetMemoryInfo_v2_t fnNvmlDeviceGetMemoryInfo_v2_ = nullptr;
    nvmlDeviceGetTemperature_t fnNvmlDeviceGetTemperature_ = nullptr;
    nvmlDeviceGetPowerUsage_t fnNvmlDeviceGetPowerUsage_ = nullptr;
    nvmlDeviceGetFanSpeed_t fnNvmlDeviceGetFanSpeed_ = nullptr;
    nvmlDeviceGetFanSpeed_v2_t fnNvmlDeviceGetFanSpeed_v2_ = nullptr;
    nvmlDeviceGetEnforcedPowerLimit_t fnNvmlDeviceGetEnforcedPowerLimit_ = nullptr;
    nvmlDeviceGetPowerManagementLimit_t fnNvmlDeviceGetPowerManagementLimit_ = nullptr;
    nvmlDeviceGetTemperatureThreshold_t fnNvmlDeviceGetTemperatureThreshold_ = nullptr;

    bool LoadNvml();
    void UnloadNvml();

    struct NvmlUtilization {
        unsigned int gpu;
        unsigned int memory;
    };

    struct NvmlMemory {
        unsigned long long total;
        unsigned long long free;
        unsigned long long used;
    };

    struct NvmlMemory_v2 {
        unsigned int version;
        unsigned long long total;
        unsigned long long reserved;
        unsigned long long free;
        unsigned long long used;
    };

    struct RawQueryData {
        char nameBuf[96] = {0};
        bool hasName = false;
        NvmlUtilization util{};
        bool hasUtil = false;
        NvmlMemory_v2 mem2{};
        bool hasMem2 = false;
        NvmlMemory mem{};
        bool hasMem = false;
        unsigned int temp = 0;
        bool hasTemp = false;
        unsigned int slowdownTemp = 0;
        bool hasSlowdownTemp = false;
        unsigned int powerMw = 0;
        bool hasPower = false;
        unsigned int powerLimitMw = 0;
        bool hasPowerLimit = false;
        unsigned int fanPct = 0;
        bool hasFanPct = false;
        unsigned int fanSpeedVal = 0;
        bool hasFanSpeedVal = false;
    };

    bool QueryDeviceRaw(void* handle, bool needName, RawQueryData* out) const;
#ifdef _WIN32
    friend bool SafeExecuteNvmlQuery(const NvmlCollector* self, void* handle, bool needName, RawQueryData* out);
#endif
};

} // namespace BareStats
