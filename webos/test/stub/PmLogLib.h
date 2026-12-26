// Stands in for webOS's PmLog: keeps what the plugin logs, if a test asks.
#pragma once

#include <atomic>
#include <cstring>
#include <mutex>
#include <string>

typedef const int* PmLogContext;

// Off by default: the lock below would hide data races from TSan.
inline std::atomic<bool> pm_record{false};
inline std::mutex pm_m;
inline std::string pm_text;  // guarded by pm_m
inline std::string pm_shown;  // the same without the debug level
// Unloads that took their full 3 s.
inline std::atomic<int> g_timeouts{0};

inline int PmLogGetContext(const char*, PmLogContext* context) {
  static const int only = 0;
  *context = &only;
  return 0;
}

inline void pmRecord(bool debug, const char* /*format*/, const char* text) {
  if (std::strstr(text, "no unloadCompleted in time")) {
    g_timeouts.fetch_add(1, std::memory_order_relaxed);
  }
  if (pm_record.load(std::memory_order_relaxed)) {
    std::lock_guard<std::mutex> lock(pm_m);
    pm_text += std::string(text) + "\n";
    if (!debug) pm_shown += std::string(text) + "\n";
  }
}

#define PmLogError(context, msgid, kv_count, ...) \
  pmRecord(false, __VA_ARGS__)
#define PmLogWarning(context, msgid, kv_count, ...) \
  pmRecord(false, __VA_ARGS__)
#define PmLogInfo(context, msgid, kv_count, ...) \
  pmRecord(false, __VA_ARGS__)
#define PmLogDebug(context, ...) pmRecord(true, __VA_ARGS__)
