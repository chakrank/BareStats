#include "nvml_collector.h"
#include <iostream>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#define LOAD_LIB(name) LoadLibraryA(name)
#define GET_SYM(handle, name) GetProcAddress(static_cast<HMODULE>(handle), name)
#define FREE_LIB(handle) FreeLibrary(static_cast<HMODULE>(handle))
#else
#include <dlfcn.h>
#include <cstdlib>
#define LOAD_LIB(name) dlopen(name, RTLD_LAZY | RTLD_LOCAL)
#define GET_SYM(handle, name) dlsym(handle, name)
#define FREE_LIB(handle) dlclose(handle)
#endif

namespace BareStats {

#ifdef _WIN32
__declspec(noinline) static int SafeExecuteNvmlInit(NvmlCollector::nvmlInit_t fn) {
    __try {
        return fn();
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -1;
    }
}

__declspec(noinline) static void SafeExecuteNvmlShutdown(NvmlCollector::nvmlShutdown_t fn) {
    __try {
        fn();
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

__declspec(noinline) static int SafeExecuteGetHandle(
    NvmlCollector::nvmlDeviceGetHandleByIndex_t fn,
    uint32_t deviceIndex,
    void** outHandle)
{
    __try {
        return fn(deviceIndex, outHandle);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -1;
    }
}

__declspec(noinline) bool SafeExecuteNvmlQuery(
    const NvmlCollector* self,
    void* handle,
    bool needName,
    NvmlCollector::RawQueryData* out)
{
    __try {
        return self->QueryDeviceRaw(handle, needName, out);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
#else
static int SafeExecuteNvmlInit(NvmlCollector::nvmlInit_t fn) {
    return fn();
}

static void SafeExecuteNvmlShutdown(NvmlCollector::nvmlShutdown_t fn) {
    fn();
}

static int SafeExecuteGetHandle(
    NvmlCollector::nvmlDeviceGetHandleByIndex_t fn,
    uint32_t deviceIndex,
    void** outHandle)
{
    return fn(deviceIndex, outHandle);
}

static bool SafeExecuteNvmlQuery(
    const NvmlCollector* self,
    void* handle,
    bool needName,
    NvmlCollector::RawQueryData* out)
{
    return self->QueryDeviceRaw(handle, needName, out);
}
#endif

NvmlCollector::NvmlCollector(const char* customDllPath) {
    LoadNvml(customDllPath);
}

NvmlCollector::~NvmlCollector() {
    UnloadNvml();
}

bool NvmlCollector::LoadNvml(const char* customDllPath) {
    if (customDllPath && customDllPath[0] != '\0') {
        customDllPath_ = customDllPath;
    }

#ifdef _WIN32
    if (!customDllPath_.empty()) {
        nvmlDll_ = LOAD_LIB(customDllPath_.c_str());
    } else {
#ifdef BARESTATS_ENABLE_TEST_MOCKS
        char envBuf[MAX_PATH];
        DWORD len = GetEnvironmentVariableA("BARESTATS_MOCK_NVML_DLL", envBuf, MAX_PATH);
        if (len > 0 && len < MAX_PATH) {
            nvmlDll_ = LOAD_LIB(envBuf);
        } else
#endif
        {
            nvmlDll_ = LoadLibraryExA("nvml.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
            if (!nvmlDll_) {
                nvmlDll_ = LoadLibraryExA("C:\\Windows\\System32\\nvml.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
            }
            if (!nvmlDll_) {
                nvmlDll_ = LOAD_LIB("C:\\Program Files\\NVIDIA Corporation\\NVSMI\\nvml.dll");
            }
        }
    }
#else
    if (!customDllPath_.empty()) {
        nvmlDll_ = LOAD_LIB(customDllPath_.c_str());
    } else {
#ifdef BARESTATS_ENABLE_TEST_MOCKS
        const char* envMock = std::getenv("BARESTATS_MOCK_NVML_SO");
        if (envMock && envMock[0] != '\0') {
            nvmlDll_ = LOAD_LIB(envMock);
        } else
#endif
        {
            nvmlDll_ = LOAD_LIB("libnvidia-ml.so.1");
            if (!nvmlDll_) {
                nvmlDll_ = LOAD_LIB("libnvidia-ml.so");
            }
        }
    }
#endif

    if (!nvmlDll_) {
        isAvailable_ = false;
        return false;
    }

    // Resolve functions
    fnNvmlInit_ = (nvmlInit_t)GET_SYM(nvmlDll_, "nvmlInit_v2");
    if (!fnNvmlInit_) {
        fnNvmlInit_ = (nvmlInit_t)GET_SYM(nvmlDll_, "nvmlInit");
    }

    fnNvmlShutdown_ = (nvmlShutdown_t)GET_SYM(nvmlDll_, "nvmlShutdown");
    
    fnNvmlDeviceGetCount_ = (nvmlDeviceGetCount_t)GET_SYM(nvmlDll_, "nvmlDeviceGetCount_v2");
    if (!fnNvmlDeviceGetCount_) {
        fnNvmlDeviceGetCount_ = (nvmlDeviceGetCount_t)GET_SYM(nvmlDll_, "nvmlDeviceGetCount");
    }

    fnNvmlDeviceGetHandleByIndex_ = (nvmlDeviceGetHandleByIndex_t)GET_SYM(nvmlDll_, "nvmlDeviceGetHandleByIndex_v2");
    if (!fnNvmlDeviceGetHandleByIndex_) {
        fnNvmlDeviceGetHandleByIndex_ = (nvmlDeviceGetHandleByIndex_t)GET_SYM(nvmlDll_, "nvmlDeviceGetHandleByIndex");
    }

    fnNvmlDeviceGetName_ = (nvmlDeviceGetName_t)GET_SYM(nvmlDll_, "nvmlDeviceGetName");
    fnNvmlDeviceGetUtilizationRates_ = (nvmlDeviceGetUtilizationRates_t)GET_SYM(nvmlDll_, "nvmlDeviceGetUtilizationRates");
    fnNvmlDeviceGetMemoryInfo_ = (nvmlDeviceGetMemoryInfo_t)GET_SYM(nvmlDll_, "nvmlDeviceGetMemoryInfo");
    fnNvmlDeviceGetMemoryInfo_v2_ = (nvmlDeviceGetMemoryInfo_v2_t)GET_SYM(nvmlDll_, "nvmlDeviceGetMemoryInfo_v2");
    fnNvmlDeviceGetTemperature_ = (nvmlDeviceGetTemperature_t)GET_SYM(nvmlDll_, "nvmlDeviceGetTemperature");
    fnNvmlDeviceGetPowerUsage_ = (nvmlDeviceGetPowerUsage_t)GET_SYM(nvmlDll_, "nvmlDeviceGetPowerUsage");
    fnNvmlDeviceGetFanSpeed_ = (nvmlDeviceGetFanSpeed_t)GET_SYM(nvmlDll_, "nvmlDeviceGetFanSpeed");
    fnNvmlDeviceGetFanSpeed_v2_ = (nvmlDeviceGetFanSpeed_v2_t)GET_SYM(nvmlDll_, "nvmlDeviceGetFanSpeed_v2");
    fnNvmlDeviceGetEnforcedPowerLimit_ = (nvmlDeviceGetEnforcedPowerLimit_t)GET_SYM(nvmlDll_, "nvmlDeviceGetEnforcedPowerLimit");
    fnNvmlDeviceGetPowerManagementLimit_ = (nvmlDeviceGetPowerManagementLimit_t)GET_SYM(nvmlDll_, "nvmlDeviceGetPowerManagementLimit");
    fnNvmlDeviceGetTemperatureThreshold_ = (nvmlDeviceGetTemperatureThreshold_t)GET_SYM(nvmlDll_, "nvmlDeviceGetTemperatureThreshold");

    if (!fnNvmlInit_ || !fnNvmlDeviceGetHandleByIndex_) {
        UnloadNvml();
        return false;
    }

    int res = SafeExecuteNvmlInit(fnNvmlInit_);
    if (res != 0) { // NVML_SUCCESS = 0
        UnloadNvml();
        return false;
    }

    isAvailable_ = true;
    return true;
}

void NvmlCollector::UnloadNvml() {
    if (isAvailable_ && fnNvmlShutdown_) {
        SafeExecuteNvmlShutdown(fnNvmlShutdown_);
    }
    if (nvmlDll_) {
        FREE_LIB(nvmlDll_);
        nvmlDll_ = nullptr;
    }
    isAvailable_ = false;
    deviceHandle_ = nullptr;
    activeDeviceIndex_ = 0xFFFFFFFF;
    fnNvmlDeviceGetMemoryInfo_v2_ = nullptr;
}

bool NvmlCollector::Recover() {
    UnloadNvml();
    return LoadNvml(customDllPath_.empty() ? nullptr : customDllPath_.c_str());
}

void NvmlCollector::Shutdown() {
    UnloadNvml();
}

bool NvmlCollector::QueryDeviceRaw(void* handle, bool needName, RawQueryData* out) const {
    if (!handle || !out) return false;

    // Get device name if not set
    if (needName && fnNvmlDeviceGetName_) {
        if (fnNvmlDeviceGetName_(handle, out->nameBuf, sizeof(out->nameBuf)) == 0) {
            out->hasName = true;
        }
    }

    // Utilization
    if (fnNvmlDeviceGetUtilizationRates_) {
        int res = fnNvmlDeviceGetUtilizationRates_(handle, &out->util);
        if (res == 0) {
            out->hasUtil = true;
        } else if (res == 1 || res == 9 || res == 15 || res == 16) {
            return false;
        }
    }

    // Memory (prefer v2 to exclude internal driver/hardware reservations)
    if (fnNvmlDeviceGetMemoryInfo_v2_) {
        out->mem2.version = static_cast<unsigned int>(sizeof(NvmlMemory_v2) | (2 << 24));
        if (fnNvmlDeviceGetMemoryInfo_v2_(handle, &out->mem2) == 0) {
            out->hasMem2 = true;
        }
    } else if (fnNvmlDeviceGetMemoryInfo_) {
        if (fnNvmlDeviceGetMemoryInfo_(handle, &out->mem) == 0) {
            out->hasMem = true;
        }
    }

    // Temperature (0 = NVML_TEMPERATURE_GPU)
    if (fnNvmlDeviceGetTemperature_) {
        if (fnNvmlDeviceGetTemperature_(handle, 0, &out->temp) == 0) {
            out->hasTemp = true;
        }
    }

    // Temperature Slowdown Threshold (1 = NVML_TEMPERATURE_THRESHOLD_SLOWDOWN)
    if (fnNvmlDeviceGetTemperatureThreshold_) {
        if (fnNvmlDeviceGetTemperatureThreshold_(handle, 1, &out->slowdownTemp) == 0) {
            out->hasSlowdownTemp = true;
        }
    }

    // Power (mW -> W)
    if (fnNvmlDeviceGetPowerUsage_) {
        if (fnNvmlDeviceGetPowerUsage_(handle, &out->powerMw) == 0) {
            out->hasPower = true;
        }
    }

    // Power Limit (mW -> W)
    if (fnNvmlDeviceGetEnforcedPowerLimit_) {
        unsigned int limitMw = 0;
        if (fnNvmlDeviceGetEnforcedPowerLimit_(handle, &limitMw) == 0 && limitMw > 0) {
            out->powerLimitMw = limitMw;
            out->hasPowerLimit = true;
        }
    }
    if (!out->hasPowerLimit && fnNvmlDeviceGetPowerManagementLimit_) {
        unsigned int limitMw = 0;
        if (fnNvmlDeviceGetPowerManagementLimit_(handle, &limitMw) == 0 && limitMw > 0) {
            out->powerLimitMw = limitMw;
            out->hasPowerLimit = true;
        }
    }

    // Fan Speed
    if (fnNvmlDeviceGetFanSpeed_) {
        if (fnNvmlDeviceGetFanSpeed_(handle, &out->fanPct) == 0) {
            out->hasFanPct = true;
        }
    }

    if (fnNvmlDeviceGetFanSpeed_v2_) {
        if (fnNvmlDeviceGetFanSpeed_v2_(handle, 0, &out->fanSpeedVal) == 0) {
            out->hasFanSpeedVal = true;
        }
    }

    return true;
}

bool NvmlCollector::Collect(GpuMetrics& metrics, uint32_t deviceIndex) {
    if (!isAvailable_ || !fnNvmlDeviceGetHandleByIndex_) {
        return false;
    }

    // Always validate and retrieve handle to guard against D3-cold / driver state resets
    void* handle = nullptr;
    int handleRes = SafeExecuteGetHandle(fnNvmlDeviceGetHandleByIndex_, deviceIndex, &handle);
    if (handleRes != 0 || !handle) {
        if (handleRes == 1 || handleRes == 9 || handleRes == 15 || handleRes == 16 || handleRes == -1) {
            // Driver reset, GPU lost, uninitialized, or access violation
            UnloadNvml();
        }
        return false;
    }

    deviceHandle_ = handle;
    activeDeviceIndex_ = deviceIndex;

    RawQueryData rawData{};
    bool needName = metrics.name.empty();

    if (!SafeExecuteNvmlQuery(this, handle, needName, &rawData)) {
        UnloadNvml();
        return false;
    }

    metrics.isAvailable = true;

    if (rawData.hasName) {
        metrics.name = rawData.nameBuf;
    }

    if (rawData.hasUtil) {
        metrics.utilizationPercent = static_cast<double>(rawData.util.gpu);
    }

    if (rawData.hasMem2) {
        metrics.memoryTotalBytes = rawData.mem2.total;
        metrics.memoryReservedBytes = rawData.mem2.reserved;
        metrics.memoryUsedBytes = rawData.mem2.used;
    } else if (rawData.hasMem) {
        metrics.memoryTotalBytes = rawData.mem.total;
        metrics.memoryUsedBytes = rawData.mem.used;
    }

    if (rawData.hasTemp) {
        metrics.temperatureC = rawData.temp;
    }

    if (rawData.hasSlowdownTemp) {
        metrics.tempSlowdownLimitC = rawData.slowdownTemp;
    }

    if (rawData.hasPower) {
        metrics.powerWatts = (rawData.powerMw + 500) / 1000;
    }

    if (rawData.hasPowerLimit) {
        metrics.powerLimitWatts = (rawData.powerLimitMw + 500) / 1000;
    }

    if (rawData.hasFanPct) {
        metrics.fanSpeedPercent = rawData.fanPct;
    }

    if (rawData.hasFanSpeedVal) {
        if (rawData.fanSpeedVal > 100) {
            metrics.fanRpm = rawData.fanSpeedVal;
        } else if (!metrics.fanSpeedPercent.has_value()) {
            metrics.fanSpeedPercent = rawData.fanSpeedVal;
        }
    }

    return true;
}

} // namespace BareStats
