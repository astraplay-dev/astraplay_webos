#pragma once
// Stubs of the Flutter C++ wrapper for the real plugin, player and messages.
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>

#include "encodable_value.h"
namespace flutter {
struct BinaryMessenger {};
struct Plugin {
  virtual ~Plugin() {}
};
struct PluginRegistrar {
  BinaryMessenger m;
  std::vector<std::unique_ptr<Plugin>> p;
  BinaryMessenger* messenger() { return &m; }
  void AddPlugin(std::unique_ptr<Plugin> x) { p.push_back(std::move(x)); }
};
struct PluginRegistrarManager {
  static PluginRegistrarManager* GetInstance() {
    static PluginRegistrarManager m;
    return &m;
  }
  template <class T>
  T* GetRegistrar(void*) {
    static T t;
    return &t;
  }
};
struct StandardMethodCodec {
  static StandardMethodCodec& GetInstance() {
    static StandardMethodCodec c;
    return c;
  }
};
template <class T = EncodableValue>
struct EventSink {
  virtual ~EventSink() {}
  virtual void Success(const T&) = 0;
  virtual void Error(const std::string&, const std::string&, const T&) = 0;
};
template <class T = EncodableValue>
struct StreamHandlerError {};
template <class T = EncodableValue>
struct StreamHandlerFunctions {
  std::function<std::unique_ptr<StreamHandlerError<T>>(
      const T*, std::unique_ptr<EventSink<T>>&&)>
      l;
  std::function<std::unique_ptr<StreamHandlerError<T>>(const T*)> c;
  template <class A, class B>
  StreamHandlerFunctions(A a, B b) : l(a), c(b) {}
};
inline std::map<std::string, std::function<void(std::unique_ptr<EventSink<>>)>>
    g_listen;
template <class T = EncodableValue>
struct EventChannel {
  std::string n;
  std::unique_ptr<StreamHandlerFunctions<T>> h;
  EventChannel(BinaryMessenger*, const std::string& n, StandardMethodCodec*)
      : n(n) {}
  void SetStreamHandler(std::unique_ptr<StreamHandlerFunctions<T>> x) {
    h = std::move(x);
    auto* p = h.get();
    g_listen[n] = [p](std::unique_ptr<EventSink<>> s) {
      p->l(nullptr, std::move(s));
    };
  }
  void SetStreamHandler(std::nullptr_t) {
    g_listen.erase(n);
    h.reset();
  }
};
template <class T>
struct MethodCall {
  std::string n;
  std::unique_ptr<T> a;
  const std::string& method_name() const { return n; }
  const T* arguments() const { return a.get(); }
};
template <class T>
struct MethodResult {
  std::function<void(const std::string&)> done;
  void f(const std::string& e) {
    if (done) done(e);
  }
  void Success() { f(""); }
  void Error(const std::string& c, const std::string&) { f(c); }
  void NotImplemented() { f("NotImplemented"); }
};
template <class T>
struct MethodResultFunctions : MethodResult<T> {
  std::function<void(const T*)> ok;
  std::function<void(const std::string&, const std::string&, const T*)> bad;
  std::function<void()> missing;
  MethodResultFunctions(
      std::function<void(const T*)> a,
      std::function<void(const std::string&, const std::string&, const T*)> b,
      std::function<void()> c)
      : ok(a), bad(b), missing(c) {}
};
struct Asked {
  std::unique_ptr<EncodableValue> arguments;
  std::shared_ptr<MethodResultFunctions<EncodableValue>> reply;
};
inline std::vector<Asked> g_asked;  // every InvokeMethod() but "log"
inline std::vector<Asked> g_logged;  // every InvokeMethod("log")
template <class T>
struct MethodChannel {
  const std::string channel;
  void InvokeMethod(const std::string& method, std::unique_ptr<T> a,
                    std::unique_ptr<MethodResultFunctions<T>> r) {
    // Also reads a member: a call on a channel that is gone must be seen.
    const bool log = method == "log" && channel == "videoplayer_webos";
    (log ? g_logged : g_asked).push_back({std::move(a), std::move(r)});
  }
  MethodChannel(BinaryMessenger*, const std::string& n, StandardMethodCodec*)
      : channel(n) {}
  using H = std::function<void(const MethodCall<T>&,
                               std::unique_ptr<MethodResult<T>>)>;
  void SetMethodCallHandler(H h) { Last() = h; }
  static H& Last() {
    static H h;
    return h;
  }
};
template <class T>
using MessageReply = std::function<void(const T&)>;
struct ByteStreamReader {};
struct ByteStreamWriter {
  void WriteByte(uint8_t) {}
};
struct StandardCodecSerializer {
  virtual ~StandardCodecSerializer() {}
  virtual void WriteValue(const EncodableValue&, ByteStreamWriter*) const {}
  virtual EncodableValue ReadValueOfType(uint8_t, ByteStreamReader*) const {
    return EncodableValue();
  }
  EncodableValue ReadValue(ByteStreamReader*) const { return EncodableValue(); }
};
struct StandardMessageCodec {
  static const StandardMessageCodec& GetInstance(
      const StandardCodecSerializer*) {
    static StandardMessageCodec c;
    return c;
  }
};
using H = std::function<void(const EncodableValue&,
                             const MessageReply<EncodableValue>&)>;
inline std::map<std::string, H> g_messages;  // by method name
template <class T = EncodableValue>
struct BasicMessageChannel {
  std::string n;
  BasicMessageChannel(BinaryMessenger*, const std::string& s,
                      const StandardMessageCodec*)
      : n(s.substr(s.rfind('.') + 1)) {}
  void SetMessageHandler(H h) { g_messages[n] = h; }
  void SetMessageHandler(std::nullptr_t) { g_messages.erase(n); }
};
}  // namespace flutter
