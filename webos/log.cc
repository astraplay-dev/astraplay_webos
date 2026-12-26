// Copyright (c) 2026, dev-vyas27
// SPDX-License-Identifier: BSD-3-Clause

#include "log.h"

#include <PmLogLib.h>
#include <glib.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <mutex>
#include <regex>
#include <utility>
#include <vector>

std::string urlForLog(const std::string& url) {
  if (url.compare(0, 9, "file:////") == 0) {
    return "file:///...";  // Create() makes this of "//host/path".
  }
  if (url.compare(0, 7, "file://") == 0) {
    return url;
  }
  static const std::regex pattern(
      "((?:[A-Za-z][A-Za-z0-9+.-]*:)?//)?"        // scheme
      "(?:[^/?#\\\\]*@)?"                         // user and password
      "((?:[A-Za-z0-9._-]+|\\[[0-9A-Fa-f:.]+\\])"  // host
      "(?::[0-9]+)?)"                             // port
      "([/?#\\\\][^]*)?");
  std::smatch match;
  // Only the start: the expression is not run over a long path or query.
  const std::string head = url.substr(0, 512);
  if (!std::regex_match(head, match, pattern)) {
    return "(unreadable URL)";
  }
  return match[1].str() + match[2].str() + (match[3].matched ? "/..." : "");
}

// Leaves only the scheme, host and port of every URL in a message: the rest,
// also the path, can carry a token. A file URL is kept. An apostrophe can be
// part of a URL, so it does not end one.
static std::string redactUrls(const std::string& text) {
  std::string out;
  size_t done = 0;
  size_t colon = 0;
  while ((colon = text.find(':', colon)) != std::string::npos) {
    size_t start = colon + 1;
    if (text.compare(start, 2, "//") == 0) {
      start += 2;
    } else if (text.compare(start, 4, "\\/\\/") == 0) {  // JSON
      start += 4;
    } else {
      ++colon;
      continue;
    }
    const size_t end =
        std::min(text.find_first_of(" \t\r\n\"<>", start), text.size());
    const bool file =
        colon >= 4 && text.compare(colon - 4, 4, "file") == 0 &&
        (colon == 4 || !std::isalnum(static_cast<unsigned char>(text[colon - 5])));
    if (!file) {
      const size_t path =
          std::min(text.find_first_of("/?#\\", start), end);
      const size_t user = text.substr(start, path - start).rfind('@');
      const size_t host = user == std::string::npos ? start : start + user + 1;
      out += text.substr(done, colon - done) + "://" +
             text.substr(host, path - host);
      if (path < end) {
        out += "/...";
      }
      done = end;
    }
    colon = end;
  }
  return out + text.substr(done);
}

std::string textForLog(const std::string& text) {
  bool file = false;
  for (size_t at = 0; at < text.size(); ++at) {
    if (text[at] == '?' && !file && at + 1 < text.size()) {
      return text.substr(0, at + 1) + "...";
    }
    const size_t slashes = text.compare(at, 2, "//") == 0         ? 2
                           : text.compare(at, 4, "\\/\\/") == 0 ? 4  // JSON
                                                                    : 0;
    const char before = at > 0 ? text[at - 1] : ' ';
    if (slashes == 0 || !std::strchr(": \t\r\n\"'(=,", before)) {
      continue;
    }
    file = before == ':' && at >= 5 && text.compare(at - 5, 4, "file") == 0 &&
           (at == 5 ||
            !std::isalnum(static_cast<unsigned char>(text[at - 6])));
    if (file) {
      at += slashes - 1;
      continue;
    }
    const size_t start = at + slashes;
    const size_t path = text.find_first_of("/?#\\ \t\r\n\"<>", start);
    if (path == std::string::npos) {
      const size_t user = text.rfind('@');
      return text.substr(0, at) + "//" +
             text.substr(user == std::string::npos || user < start ? start
                                                                   : user + 1);
    }
    if (text.find('@', path) != std::string::npos) {
      return text.substr(0, at) + "//...";  // Could be a password up to there.
    }
    const std::string host = text.substr(start, path - start);
    const size_t user = host.rfind('@');
    return text.substr(0, at) + "//" +
           (user == std::string::npos ? host : host.substr(user + 1)) + "/...";
  }
  return text;
}

// The value of the JSON string [raw], without its quotes.
static std::string decodeJson(const std::string& raw) {
  std::string out;
  const auto unit = [&raw](size_t at) -> gunichar {  // of "\uXXXX"
    return raw.compare(at, 2, "\\u") == 0
               ? std::strtoul(raw.substr(at + 2, 4).c_str(), nullptr, 16)
               : 0;
  };
  for (size_t at = 0; at < raw.size(); ++at) {
    if (raw[at] != '\\' || at + 1 == raw.size()) {
      out += raw[at];
      continue;
    }
    if (raw[at + 1] != 'u') {
      static const char kNames[] = "bfnrt";
      const char* const name = std::strchr(kNames, raw[++at]);
      out += name ? "\b\f\n\r\t"[name - kNames] : raw[at];
      continue;
    }
    gunichar c = unit(at);
    at += 5;
    if (c >= 0xD800 && c < 0xDC00) {
      const gunichar low = at + 1 < raw.size() ? unit(at + 1) : 0;
      if (low >= 0xDC00 && low < 0xE000) {
        c = 0x10000 + ((c - 0xD800) << 10) + (low - 0xDC00);
        at += 6;
      }
    }
    char utf8[6];
    out.append(utf8, g_unichar_to_utf8(g_unichar_validate(c) ? c : 0xFFFD, utf8));
  }
  return out;
}

static std::string encodeJson(const std::string& text) {
  std::string out;
  for (const char c : text) {
    if (static_cast<unsigned char>(c) < 0x20) {
      char code[8];
      g_snprintf(code, sizeof(code), "\\u%04x", c);
      out += code;
      continue;
    }
    if (c == '"' || c == '\\') {
      out += '\\';
    }
    out += c;
  }
  return out;
}

// textForLog() for every string of a JSON text. The rest, and a string that has
// nothing to hide, stays as it was written.
static std::string cutJsonUrls(const std::string& json) {
  std::string out;
  size_t at = 0;
  while (at < json.size()) {
    out += json[at];
    if (json[at++] != '"') {
      continue;
    }
    size_t end = at;
    while (end < json.size() && json[end] != '"') {
      end += json[end] == '\\' ? 2 : 1;
    }
    end = std::min(end, json.size());
    const std::string raw = json.substr(at, end - at);
    const std::string value = decodeJson(raw);
    const std::string shown = textForLog(value);
    out += shown == value ? raw : encodeJson(shown);
    at = end;
    if (at < json.size()) {
      out += json[at++];
    }
  }
  return out;
}

static std::atomic<bool> s_verbose{false};

// The way of the lines to Dart. They come from any thread, also under the locks of
// the players, so nothing else is locked or logged while [mutex] is held. [send]
// is called on the main loop only, without the lock.
struct LogForward {
  std::mutex mutex;
  const void* owner = nullptr;
  LogSender send;
  GMainContext* context = nullptr;
  GSource* source = nullptr;  // queued sendLogBatch()
  struct Entry {
    std::string text;
    size_t dropped = 0;  // not 0: stands for this many lines
  };
  std::deque<Entry> queue;
  // Dart has not answered the last batch yet.
  bool waiting = false;
  // Which batches an answer can be to: a Dart that is gone never answers.
  uint64_t generation = 0;

  // The next three need the lock.
  void schedule();
  void clearSource() {
    if (source) {
      g_source_destroy(source);
      source = nullptr;
    }
  }
  void reset() {
    clearSource();
    waiting = false;
    ++generation;
  }
};

// Never destroyed: a thread of the platform can log while the process ends.
static LogForward& logForward() {
  static LogForward* const forward = new LogForward;
  return *forward;
}

static gboolean sendLogBatch(gpointer) {
  static constexpr size_t kBatch = 50;
  LogForward& f = logForward();
  std::vector<std::string> lines;
  LogSender send;
  uint64_t generation;
  {
    std::lock_guard<std::mutex> lock(f.mutex);
    f.source = nullptr;
    while (!f.queue.empty() && lines.size() < kBatch) {
      LogForward::Entry& entry = f.queue.front();
      lines.push_back(entry.dropped ? std::to_string(entry.dropped) +
                                          " lines dropped"
                                    : std::move(entry.text));
      f.queue.pop_front();
    }
    if (lines.empty() || !f.send) {
      return G_SOURCE_REMOVE;
    }
    f.waiting = true;
    generation = f.generation;
    send = f.send;
  }
  send(lines, [generation] {
    LogForward& f = logForward();
    std::lock_guard<std::mutex> lock(f.mutex);
    if (f.generation == generation) {
      f.waiting = false;
      f.schedule();
    }
  });
  return G_SOURCE_REMOVE;
}

void LogForward::schedule() {
  if (source || waiting || queue.empty() || !send) {
    return;
  }
  source = g_idle_source_new();
  g_source_set_callback(source, sendLogBatch, nullptr, nullptr);
  g_source_attach(source, context);
  g_source_unref(source);  // The context keeps it until it has run.
}

static void forwardLine(const std::string& text) {
  // Dart prints about 12 kB per second, so a flood must not pile up here.
  static constexpr size_t kMaxLines = 500;
  static constexpr size_t kMaxBytes = 4096;
  // The codec of the channel fails on bytes that are not UTF-8.
  gchar* const valid =
      g_utf8_make_valid(text.data(), std::min(text.size(), kMaxBytes));
  std::string line = valid;
  g_free(valid);

  LogForward& f = logForward();
  std::lock_guard<std::mutex> lock(f.mutex);
  if (!s_verbose || !f.send) {
    return;
  }
  if (f.queue.size() < kMaxLines) {
    f.queue.push_back({std::move(line)});
  } else {
    if (!f.queue.back().dropped) {
      f.queue.push_back({});
    }
    ++f.queue.back().dropped;
  }
  f.schedule();
}

void startLogForward(const void* owner, LogSender send) {
  LogForward& f = logForward();
  std::lock_guard<std::mutex> lock(f.mutex);
  f.reset();
  f.queue.clear();
  if (f.context) {
    g_main_context_unref(f.context);
  }
  f.context = g_main_context_ref_thread_default();
  f.owner = owner;
  f.send = std::move(send);
}

void stopLogForward(const void* owner) {
  LogForward& f = logForward();
  std::lock_guard<std::mutex> lock(f.mutex);
  if (f.owner != owner) {
    return;
  }
  f.reset();
  f.queue.clear();
  f.owner = nullptr;
  f.send = nullptr;
}

void setVerboseLogging(bool on) {
  LogForward& f = logForward();
  std::lock_guard<std::mutex> lock(f.mutex);
  s_verbose = on;
  // Also when it was on: this can be a new Dart, after a hot restart.
  f.reset();
  if (!on) {
    f.queue.clear();
  }
  f.schedule();
}

static LogLine::Level eventLevel() {
  return s_verbose ? LogLine::Level::kInfo : LogLine::Level::kDebug;
}

void logHiddenEvent(const char* tag, int slot, const char* what, size_t size) {
  LogLine(eventLevel(), tag)
      << "event[" << slot << "]: " << what << ", " << size << " bytes";
}

void logEvent(const char* tag, int slot, const std::string& json) {
  // PmLog writes only the start of a message over 1024 bytes ("MSG_TRUNCATED" in
  // the PmLogLib source of webOS OSE), so a long event is logged in parts.
  static constexpr size_t kPart = 800;
  const std::string text = cutJsonUrls(json);
  std::vector<std::string> parts;
  for (size_t at = 0; at < text.size();) {
    size_t end = std::min(at + kPart, text.size());
    while (end < text.size() && end > at + 1 && (text[end] & 0xC0) == 0x80) {
      --end;  // Not inside a character.
    }
    parts.push_back(text.substr(at, end - at));
    at = end;
  }
  for (size_t i = 0; i < parts.size(); ++i) {
    LogLine line(eventLevel(), tag);
    line << "event[" << slot << "]";
    if (parts.size() > 1) {
      line << " " << i + 1 << "/" << parts.size();
    }
    line << ": " << parts[i];
  }
}

static PmLogContext logContext() {
  static const PmLogContext context = [] {
    PmLogContext found = nullptr;
    PmLogGetContext("astraplay_webos", &found);
    return found;
  }();
  return context;
}

LogLine::~LogLine() {
  const std::string text = redactUrls(text_.str());
  switch (level_) {
    case Level::kError:
      PmLogError(logContext(), "VIDEO_PLAYER", 0, "%s", text.c_str());
      break;
    case Level::kWarning:
      PmLogWarning(logContext(), "VIDEO_PLAYER", 0, "%s", text.c_str());
      break;
    case Level::kInfo:
      PmLogInfo(logContext(), "VIDEO_PLAYER", 0, "%s", text.c_str());
      break;
    case Level::kDebug:
      PmLogDebug(logContext(), "%s", text.c_str());
      return;
  }
  if (s_verbose) {
    forwardLine(text);
  }
}
