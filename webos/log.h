// Copyright (c) 2026, dev-vyas27
// SPDX-License-Identifier: BSD-3-Clause

#ifndef WEBOS_VIDEO_PLAYER_LOG_H_
#define WEBOS_VIDEO_PLAYER_LOG_H_

#include <functional>
#include <sstream>
#include <string>
#include <vector>

// What the log may show of a URL: its scheme, host and port. Use it for every
// URL the code holds; the search for URLs in a message is only a second net,
// as a text does not say where a URL ends. A file URL is returned as it is.
std::string urlForLog(const std::string& url);

// What the log may show of a text from elsewhere, such as an error of the
// platform. It ends at the first URL, of which the scheme, host and port are
// left, or after the first question mark, as a text does not say where a URL
// ends. Without a scheme only a URL that starts with "//" is known as one. A file
// URL is kept.
std::string textForLog(const std::string& text);

// Whether logEvent() writes at info level, and every line from that level on also
// goes to the sender below. Any thread. Off by default.
void setVerboseLogging(bool on);

// Sends log lines to Dart and calls [done] once Dart has answered, whatever the
// answer. It must keep [done] apart from [owner], which can be gone by then.
using LogSender = std::function<void(const std::vector<std::string>& lines,
                                     std::function<void()> done)>;
// From now on [send] gets the lines, on the main loop of the calling thread. The
// last owner counts.
void startLogForward(const void* owner, LogSender send);
// Call it on that same thread before [owner] goes: [send] is not called after it.
void stopLogForward(const void* owner);

// Logs an event of the platform, at debug level unless verbose logging is on.
// [json] must be JSON without licence data. Its strings are cut by textForLog().
void logEvent(const char* tag, int slot, const std::string& json);
// The same for one that may not be shown: only [what] and the size.
void logHiddenEvent(const char* tag, int slot, const char* what, size_t size);

// One line for the system log (PmLog), and with verbose logging also for Dart,
// written when the statement ends:
//   LogInfo(TAG) << "loaded " << id;
class LogLine {
 public:
  enum class Level { kDebug, kInfo, kWarning, kError };

  LogLine(Level level, const char* tag) : level_(level) { text_ << tag << " "; }
  ~LogLine();
  LogLine(const LogLine&) = delete;
  LogLine& operator=(const LogLine&) = delete;

  template <typename T>
  LogLine& operator<<(const T& value) {
    text_ << value;
    return *this;
  }

 private:
  const Level level_;
  std::ostringstream text_;
};

#define LogDebug(tag) LogLine(LogLine::Level::kDebug, tag)
#define LogInfo(tag) LogLine(LogLine::Level::kInfo, tag)
#define LogWarn(tag) LogLine(LogLine::Level::kWarning, tag)
#define LogError(tag) LogLine(LogLine::Level::kError, tag)

#endif  // WEBOS_VIDEO_PLAYER_LOG_H_
