// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 YearNorth
// From the MultiMonitor plugin.
#include "monitor/gpu-usage.hpp"

#include <algorithm>

#if defined(__APPLE__)
#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/IOKitLib.h>
#elif defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX // std::max, not the macro of windows.h.
#endif
#include <windows.h>
#include <pdh.h>
#include <pdhmsg.h>
#include <map>
#include <string>
#include <vector>
#endif

namespace matrix {

#if defined(__APPLE__)

struct GpuUsage::Platform {};

GpuUsage::GpuUsage() = default;
GpuUsage::~GpuUsage() = default;

double GpuUsage::sample()
{
  io_iterator_t iterator = IO_OBJECT_NULL;
  if (IOServiceGetMatchingServices(kIOMainPortDefault, IOServiceMatching("IOAccelerator"), &iterator) !=
      KERN_SUCCESS)
    return -1;
  double result = -1;
  io_registry_entry_t entry;
  while ((entry = IOIteratorNext(iterator)) != IO_OBJECT_NULL) {
    CFTypeRef statistics = IORegistryEntryCreateCFProperty(entry, CFSTR("PerformanceStatistics"),
                      kCFAllocatorDefault, 0);
    if (statistics && CFGetTypeID(statistics) == CFDictionaryGetTypeID()) {
      const auto value = CFDictionaryGetValue(static_cast<CFDictionaryRef>(statistics),
                CFSTR("Device Utilization %"));
      long long percent = 0;
      if (value && CFGetTypeID(value) == CFNumberGetTypeID() &&
          CFNumberGetValue(static_cast<CFNumberRef>(value), kCFNumberLongLongType, &percent))
        result = std::max(result, double(percent)); // Several GPUs: the busiest.
    }
    if (statistics)
      CFRelease(statistics);
    IOObjectRelease(entry);
  }
  IOObjectRelease(iterator);
  return result < 0 ? -1 : std::clamp(result, 0.0, 100.0);
}

#elif defined(_WIN32)

struct GpuUsage::Platform {
  PDH_HQUERY query = nullptr;
  PDH_HCOUNTER counter = nullptr;
  bool primed = false; // Rates need two collections.
};

GpuUsage::GpuUsage() : platform_(std::make_unique<Platform>())
{
  if (PdhOpenQueryW(nullptr, 0, &platform_->query) != ERROR_SUCCESS) {
    platform_->query = nullptr;
    return;
  }
  // English names: the same on every Windows language.
  if (PdhAddEnglishCounterW(platform_->query, L"\\GPU Engine(*engtype_3D)\\Utilization Percentage", 0,
          &platform_->counter) != ERROR_SUCCESS) {
    PdhCloseQuery(platform_->query);
    platform_->query = nullptr;
  }
}

GpuUsage::~GpuUsage()
{
  if (platform_ && platform_->query)
    PdhCloseQuery(platform_->query);
}

double GpuUsage::sample()
{
  if (!platform_->query || PdhCollectQueryData(platform_->query) != ERROR_SUCCESS)
    return -1;
  if (!platform_->primed) {
    platform_->primed = true;
    return -1;
  }
  DWORD size = 0;
  DWORD count = 0;
  if (PdhGetFormattedCounterArrayW(platform_->counter, PDH_FMT_DOUBLE, &size, &count, nullptr) !=
      PDH_STATUS(PDH_MORE_DATA))
    return -1;
  std::vector<unsigned char> buffer(size);
  auto *items = reinterpret_cast<PDH_FMT_COUNTERVALUE_ITEM_W *>(buffer.data());
  if (PdhGetFormattedCounterArrayW(platform_->counter, PDH_FMT_DOUBLE, &size, &count, items) != ERROR_SUCCESS)
    return -1;
  // As Task Manager: the processes on each 3D engine add up; the busiest engine is the GPU's use.
  // Instance names read "pid_<n>_luid_<a>_<b>_phys_<p>_eng_<e>_engtype_3D".
  std::map<std::wstring, double> engines;
  for (DWORD i = 0; i < count; ++i) {
    if (items[i].FmtValue.CStatus != ERROR_SUCCESS)
      continue;
    const std::wstring name = items[i].szName;
    const auto luid = name.find(L"luid_");
    engines[luid == std::wstring::npos ? name : name.substr(luid)] += items[i].FmtValue.doubleValue;
  }
  double busiest = 0;
  for (const auto &engine : engines)
    busiest = std::max(busiest, engine.second);
  return std::clamp(busiest, 0.0, 100.0);
}

#else

struct GpuUsage::Platform {};
GpuUsage::GpuUsage() = default;
GpuUsage::~GpuUsage() = default;
double GpuUsage::sample()
{
  return -1;
}

#endif

} // namespace matrix
