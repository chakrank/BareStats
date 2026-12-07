#include "igcl_collector.h"
#include <cmath>

namespace BareStats {

__declspec(noinline) static int SafeCtlInit(IgclCollector::ctlInit_t fn, IgclCollector::CtlInitArgs* args, void** outHandle) {
    __try {
        return fn(args, outHandle);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -1;
    }
}

__declspec(noinline) static void SafeCtlClose(IgclCollector::ctlClose_t fn, void* handle) {
    __try {
        fn(handle);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

__declspec(noinline) static int SafeCtlEnumerateDevices(IgclCollector::ctlEnumerateDevices_t fn, void* handle, uint32_t* count, void** devices) {
    __try {
        return fn(handle, count, devices);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -1;
    }
}

__declspec(noinline) bool SafeExecuteIgclQuery(
    const IgclCollector* self,
    void* hDevice,
    IgclCollector::IgclRawQueryData* out)
{
    __try {
        return self->QueryDeviceRaw(hDevice, out);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

IgclCollector::IgclCollector(const char* customDllPath) {
    LoadIgcl(customDllPath);
}

IgclCollector::~IgclCollector() {
    Shutdown();
}

bool IgclCollector::LoadIgcl(const char* customDllPath) {
    if (isAvailable_) return true;

    if (customDllPath && customDllPath[0] != '\0') {
        customDllPath_ = customDllPath;
    }

    if (!customDllPath_.empty()) {
        igclDll_ = LoadLibraryA(customDllPath_.c_str());
    } else {
#ifdef BARESTATS_ENABLE_TEST_MOCKS
        char envBuf[MAX_PATH];
        DWORD len = GetEnvironmentVariableA("BARESTATS_MOCK_IGCL_DLL", envBuf, MAX_PATH);
        if (len > 0 && len < MAX_PATH) {
            igclDll_ = LoadLibraryA(envBuf);
        } else
#endif
        {
            igclDll_ = LoadLibraryExA("ControlLib.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        }
    }

    if (!igclDll_) {
        return false;
    }

    fnCtlInit_ = (ctlInit_t)GetProcAddress(igclDll_, "ctlInit");
    fnCtlClose_ = (ctlClose_t)GetProcAddress(igclDll_, "ctlClose");
    fnCtlEnumerateDevices_ = (ctlEnumerateDevices_t)GetProcAddress(igclDll_, "ctlEnumerateDevices");
    fnCtlGetTemperature_ = (ctlGetTemperature_t)GetProcAddress(igclDll_, "ctlGetTemperature");
    fnCtlGetPowerTelemetry_ = (ctlGetPowerTelemetry_t)GetProcAddress(igclDll_, "ctlGetPowerTelemetry");
    fnCtlGetFanSpeed_ = (ctlGetFanSpeed_t)GetProcAddress(igclDll_, "ctlGetFanSpeed");

    if (!fnCtlInit_ || !fnCtlClose_ || !fnCtlEnumerateDevices_) {
        UnloadIgcl();
        return false;
    }

    CtlInitArgs initArgs{};
    initArgs.Size = sizeof(CtlInitArgs);
    initArgs.Version = 0;
    initArgs.AppVersion = 0x00010000; // 1.0

    if (SafeCtlInit(fnCtlInit_, &initArgs, &apiHandle_) != 0 || !apiHandle_) {
        UnloadIgcl();
        return false;
    }

    isAvailable_ = true;
    return true;
}

void IgclCollector::UnloadIgcl() {
    if (fnCtlClose_ && apiHandle_) {
        SafeCtlClose(fnCtlClose_, apiHandle_);
        apiHandle_ = nullptr;
    }

    if (igclDll_) {
        FreeLibrary(igclDll_);
        igclDll_ = nullptr;
    }

    isAvailable_ = false;
}

bool IgclCollector::Recover() {
    Shutdown();
    return LoadIgcl(customDllPath_.empty() ? nullptr : customDllPath_.c_str());
}

void IgclCollector::Shutdown() {
    UnloadIgcl();
}

bool IgclCollector::QueryDeviceRaw(void* hDevice, IgclRawQueryData* out) const {
    if (!hDevice || !out) return false;

    // 1. Temperature
    if (fnCtlGetTemperature_) {
        CtlThermalArgs thermArgs{};
        thermArgs.Size = sizeof(CtlThermalArgs);
        thermArgs.Version = 0;
        thermArgs.SensorType = 0; // Global/Package sensor
        double tempVal = 0.0;
        if (fnCtlGetTemperature_(hDevice, &thermArgs, &tempVal) == 0 && tempVal > 0.0) {
            out->tempC = static_cast<uint32_t>(std::round(tempVal));
            out->hasTemp = true;
        }
    }

    // 2. Power Telemetry
    if (fnCtlGetPowerTelemetry_) {
        CtlPowerArgs pwrArgs{};
        pwrArgs.Size = sizeof(CtlPowerArgs);
        pwrArgs.Version = 0;
        CtlPowerTelemetry pwrTelem{};
        pwrTelem.Size = sizeof(CtlPowerTelemetry);
        pwrTelem.Version = 0;
        if (fnCtlGetPowerTelemetry_(hDevice, &pwrArgs, &pwrTelem) == 0 && pwrTelem.bSupported) {
            if (pwrTelem.CurrentPowerWatts > 0.0) {
                out->powerWatts = static_cast<uint32_t>(std::round(pwrTelem.CurrentPowerWatts));
                out->hasPower = true;
            }
            if (pwrTelem.SustainedPowerLimitWatts > 0.0) {
                out->powerLimitWatts = static_cast<uint32_t>(std::round(pwrTelem.SustainedPowerLimitWatts));
                out->hasPowerLimit = true;
            }
        }
    }

    // 3. Fan Speed
    if (fnCtlGetFanSpeed_) {
        CtlFanSpeed fanSpeed{};
        fanSpeed.Size = sizeof(CtlFanSpeed);
        fanSpeed.Version = 0;
        if (fnCtlGetFanSpeed_(hDevice, nullptr, &fanSpeed) == 0) {
            if (fanSpeed.SpeedRPM > 0) {
                out->fanRpm = static_cast<uint32_t>(fanSpeed.SpeedRPM);
                out->hasFanRpm = true;
            }
            if (fanSpeed.SpeedPercent >= 0) {
                out->fanPct = static_cast<uint32_t>(fanSpeed.SpeedPercent);
                out->hasFanPct = true;
            }
        }
    }

    return true;
}

bool IgclCollector::Collect(GpuMetrics& metrics, uint32_t deviceIndex) {
    if (!isAvailable_ || !apiHandle_ || !fnCtlEnumerateDevices_) {
        return false;
    }

    uint32_t deviceCount = 0;
    if (SafeCtlEnumerateDevices(fnCtlEnumerateDevices_, apiHandle_, &deviceCount, nullptr) != 0 || deviceCount == 0) {
        UnloadIgcl();
        return false;
    }

    std::vector<void*> devices(deviceCount, nullptr);
    if (SafeCtlEnumerateDevices(fnCtlEnumerateDevices_, apiHandle_, &deviceCount, devices.data()) != 0) {
        UnloadIgcl();
        return false;
    }

    uint32_t targetIdx = (deviceIndex < deviceCount) ? deviceIndex : 0;
    void* hDevice = devices[targetIdx];
    if (!hDevice) {
        return false;
    }

    IgclRawQueryData rawData{};
    if (!SafeExecuteIgclQuery(this, hDevice, &rawData)) {
        UnloadIgcl();
        return false;
    }

    metrics.isAvailable = true;

    if (rawData.hasTemp) {
        metrics.temperatureC = rawData.tempC;
    }
    if (rawData.hasPower) {
        metrics.powerWatts = rawData.powerWatts;
    }
    if (rawData.hasPowerLimit) {
        metrics.powerLimitWatts = rawData.powerLimitWatts;
    }
    if (rawData.hasFanRpm) {
        metrics.fanRpm = rawData.fanRpm;
    }
    if (rawData.hasFanPct) {
        metrics.fanSpeedPercent = rawData.fanPct;
    }

    return true;
}

} // namespace BareStats
