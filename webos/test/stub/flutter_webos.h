#pragma once
#include <functional>
#include <map>
#include <string>
typedef void* FlutterDesktopViewRef;
typedef void* FlutterDesktopPluginRegistrarRef;
inline std::map<std::string, std::function<void(const std::string&)>> g_view;
inline void FlutterDesktopViewAddListener(
    FlutterDesktopViewRef, const std::string& w,
    std::function<void(const std::string&)> f) {
  g_view[w] = f;
}
inline FlutterDesktopViewRef FlutterDesktopPluginRegistrarGetView(
    FlutterDesktopPluginRegistrarRef) {
  return nullptr;
}
