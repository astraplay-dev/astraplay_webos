// SPDX-FileCopyrightText: Copyright 2023 LG Electronics Inc.
// SPDX-License-Identifier: BSD-3-Clause

#include <pbnjson.hpp>
#include <NDL/NDL_media.h>

#include "webos_player.h"
#include "plugin_player_delegate.h"
#include "log.h"
#include "video_player.h"
#include <glib.h>

#include <algorithm>
#include <cstdio>
#include <iterator>
#ifdef TAG
#undef TAG
#endif
#define TAG "WebOSPlayer::"

/******************************************************/
/*                 Simple Json writer                 */
/******************************************************/
class JsonWriter {
public:
  JsonWriter() {}
  ~JsonWriter() {}

  void StartObject() {
    if (!start_) {
      string_buf_ += ",";
    }
    string_buf_ += "{";
    start_ = true;
  }

  void Key(const std::string& key) {
    if (!start_) {
      string_buf_ += ",";
    }
    AddString(key);
    string_buf_ += ":";
    start_ = true;
  }

  void String(const std::string& value) {
    if (!start_) {
      string_buf_ += ",";
    }
    AddString(value);
    start_ = false;
  }

  void Bool(bool set) {
    if (!start_) {
      string_buf_ += ",";
    }
    string_buf_ += set ? "true" : "false";
    start_ = false;
  }

  void Int64(int64_t start_position) {
    if (!start_) {
      string_buf_ += ",";
    }
    string_buf_ += std::to_string(start_position);
    start_ = false;
  }

  void EndObject() {
    string_buf_ += "}";
  }

  std::string GetString() {
    return string_buf_;
  }

private:
  void AddString(const std::string& text) {
    string_buf_ += '"';
    for (const char c : text) {
      if (c == '"' || c == '\\') {
        string_buf_ += '\\';
        string_buf_ += c;
      } else if (static_cast<unsigned char>(c) < 0x20) {
        char code[8];
        snprintf(code, sizeof(code), "\\u%04x", c);
        string_buf_ += code;
      } else {
        string_buf_ += c;
      }
    }
    string_buf_ += '"';
  }

  std::string string_buf_;
  bool start_ = true;
};

// Why the last call of the platform failed.
static std::string platformError() {
  const char* const text = NDL_MediaGetError();
  return text && *text ? text : "refused by the platform";
}

// The resolution cap of the load option. LG's native guide says the option
// "is same as mediaOption of standard web API" ("webOS NDK API Reference
// Guide" p. 36); the web page documents option.adaptiveStreaming.maxWidth and
// maxHeight (numbers, default 1920 and 1080):
// https://webostv.developer.lge.com/develop/guides/mediaoption-parameter
static void writeMaxSize(JsonWriter& writer, int max_width, int max_height) {
  writer.Key("adaptiveStreaming");
  writer.StartObject();
    writer.Key("maxWidth");
    writer.Int64(max_width);
    writer.Key("maxHeight");
    writer.Int64(max_height);
  writer.EndObject();
}

/******************************************************/
/*                 Event parsing                      */
/******************************************************/
// Reads the fields a sourceInfo videoTrackInfo[] entry and a videoInfo event
// have in common ("webOS NDK API Reference Guide" p. 48).
static WebOSPlayer::VideoTrackInfoCb parseVideoTrack(pbnjson::JValue json) {
  WebOSPlayer::VideoTrackInfoCb track;
  if (json["width"].isNumber())     track.width = json["width"].asNumber<int32_t>();
  if (json["height"].isNumber())    track.height = json["height"].asNumber<int32_t>();
  if (json["bitrate"].isNumber())   track.bitrate = json["bitrate"].asNumber<int64_t>();
  if (json["frameRate"].isNumber()) track.frame_rate = json["frameRate"].asNumber<double>();
  if (json["codec"].isString())     track.codec = json["codec"].asString();
  return track;
}

// programInfo[].duration, a double in ms (p. 48). The guide does not say what
// it is for a live stream: anything that cannot be a duration counts as none.
static int64_t parseDuration(pbnjson::JValue json) {
  const double ms = json.isNumber() ? json.asNumber<double>() : 0;
  return ms >= 1 && ms < 9e15 ? static_cast<int64_t>(ms) : 0;
}

/******************************************************/
/*                 Static state                       */
/******************************************************/
GMainContext* WebOSPlayer::s_main_context_ = nullptr;
WebOSPlayer* WebOSPlayer::s_slots_[WebOSPlayer::kMaxSlots] = { nullptr };
std::mutex WebOSPlayer::s_slots_mutex_;
bool WebOSPlayer::s_lib_initialized_ = false;
bool WebOSPlayer::s_slot_initialized_[WebOSPlayer::kMaxSlots] = { false };
std::string WebOSPlayer::s_slot_window_id_[WebOSPlayer::kMaxSlots];

std::deque<WebOSPlayer::OldPipeline>
    WebOSPlayer::s_slot_old_[WebOSPlayer::kMaxSlots];
int WebOSPlayer::s_slot_unknown_[WebOSPlayer::kMaxSlots] = { 0 };
int64_t WebOSPlayer::s_slot_unknown_until_[WebOSPlayer::kMaxSlots] = { 0 };
std::deque<WebOSPlayer*> WebOSPlayer::s_slot_queue_;

bool WebOSPlayer::allocateSlot() {
  std::lock_guard<std::mutex> lock(s_slots_mutex_);
  for (int i = 0; i < kMaxSlots; ++i) {
    if (s_slots_[i] == nullptr) {
      s_slots_[i] = this;
      slot_ = i;
      return true;
    }
  }
  return false;
}

// After this no event reaches this instance: dispatchEvent() holds the same
// mutex for as long as it uses one.
void WebOSPlayer::releaseSlot() {
  {
    std::lock_guard<std::mutex> lock(s_slots_mutex_);
    if (slot_ >= 0) {
      s_slots_[slot_] = nullptr;
      slot_ = -1;
    }
  }
  wakeSlotQueue();
}

void WebOSPlayer::leaveSlotQueue() {
  auto it = std::find(s_slot_queue_.begin(), s_slot_queue_.end(), this);
  if (it != s_slot_queue_.end()) {
    s_slot_queue_.erase(it);
  }
  if (slot_source_) {
    // It was this one's turn: pass it on.
    g_source_destroy(slot_source_);
    slot_source_ = nullptr;
    wakeSlotQueue();
  }
}

// Lets the first waiting player try again on the next main loop turn. Not
// here: this runs inside the destructor of the player that had the slot.
void WebOSPlayer::wakeSlotQueue() {
  if (s_slot_queue_.empty()) {
    return;
  }
  WebOSPlayer* first = s_slot_queue_.front();
  if (first->slot_source_ == nullptr) {
    first->slot_source_ = attachToGMainLoop([](void* data) -> int {
      WebOSPlayer* self = (WebOSPlayer*)data;
      self->slot_source_ = nullptr;
      self->runWaitingLoad();
      return G_SOURCE_REMOVE;
    }, first);
  }
}

void WebOSPlayer::OnSlotEvent_0(char* event) { dispatchEvent(0, event); }
void WebOSPlayer::OnSlotEvent_1(char* event) { dispatchEvent(1, event); }
void WebOSPlayer::OnSlotEvent_2(char* event) { dispatchEvent(2, event); }
void WebOSPlayer::OnSlotEvent_3(char* event) { dispatchEvent(3, event); }
void WebOSPlayer::OnSlotEvent_4(char* event) { dispatchEvent(4, event); }

// Holds the slot-table mutex for the duration of the dispatch so the
// instance cannot be torn down underneath us.
void WebOSPlayer::dispatchEvent(int slot, char* event) {
  std::lock_guard<std::mutex> lock(s_slots_mutex_);
  if (slot < 0 || slot >= kMaxSlots) {
    return;
  }
  WebOSPlayer* self = s_slots_[slot];
  if (self == nullptr) {
    return;
  }
  if (event == nullptr) {
    return;
  }
  self->handleEvent(std::string(event));
}

/******************************************************/
/*                 WebOS Player                       */
/******************************************************/
WebOSPlayer::WebOSPlayer(PluginPlayerDelegate* delegate, const std::string& window_id)
    : delegate_(delegate)
    , window_id_(window_id)
    , slot_(-1)
    , visibility_(false)
    , speed_(1.0)
    , volume_(100)
    , audio_out_(true)
    , state_(UNLOADED)
    , current_(0)
    , duration_(0)
    , seekable_(false)
    , has_video_(false)
    , has_audio_(false)
    , videoW_(0)
    , videoH_(0)
    , buffering_(false) {
  if (s_main_context_ == nullptr) {
    s_main_context_ = g_main_context_ref_thread_default();
  }
}

// Takes a slot for this player, which keeps it until it is destroyed. A slot
// is free only once the unload of its last pipeline is over.
WebOSPlayer::SlotResult WebOSPlayer::acquireSlot() {
  if (slot_ >= 0) {
    return kSlotReady;
  }
  if ((!s_slot_queue_.empty() && s_slot_queue_.front() != this) ||
      !allocateSlot()) {
    if (std::find(s_slot_queue_.begin(), s_slot_queue_.end(), this) ==
        s_slot_queue_.end()) {
      s_slot_queue_.push_back(this);
      LogInfo(TAG) << "every slot is in use, waiting for one";
    }
    return kSlotBusy;
  }
  if (!s_slot_queue_.empty()) {
    s_slot_queue_.pop_front();
    wakeSlotQueue();
  }

  const std::string& window_id = window_id_;
  if (NDL_MediaSetPlayer(slot_) != 0) {
    LogError(TAG) << "NDL_MediaSetPlayer(" << slot_ << ") failed";
    releaseSlot();
    return kSlotFailed;
  }

  static void (*trampolines[kMaxSlots])(char*) = {
    OnSlotEvent_0, OnSlotEvent_1, OnSlotEvent_2, OnSlotEvent_3, OnSlotEvent_4
  };

  if (!s_slot_initialized_[slot_]) {
    // Bind the caller's (Flutter) external windowId at init so the platform
    // renders the video plane onto the app's own surface. The windowId is
    // bound once per slot at init; an empty windowId uses the default behavior.
    if (NDL_MediaInitWithWindowId(
            0, window_id.empty() ? nullptr : window_id.c_str()) != 0) {
      LogError(TAG) << "NDL_MediaInitWithWindowId(" << slot_ << ") failed";
      releaseSlot();
      return kSlotFailed;
    }
    if (NDL_MediaSubscribeEvents(trampolines[slot_]) != 0) {
      LogError(TAG) << "NDL_MediaSubscribeEvents(" << slot_ << ") failed";
    }
    s_slot_initialized_[slot_] = true;
    s_slot_window_id_[slot_] = window_id;
    LogInfo(TAG) << "slot[" << slot_ << "] init complete (windowId=" << window_id << ")";
  } else {
    // The previous instance on this slot dropped its event subscription in its
    // dtor; re-subscribe the trampoline here. Per-slot init is kept alive for
    // the process lifetime on purpose.
    if (NDL_MediaSubscribeEvents(trampolines[slot_]) != 0) {
      LogWarn(TAG) << "NDL_MediaSubscribeEvents(" << slot_
                   << ") re-subscribe failed (likely already subscribed)";
    }
    // The windowId is bound once per slot at init and is not rebound on reuse,
    // so a reused slot keeps its original windowId. This is benign: video
    // position/size is driven by the exported window (webos/exported_windows)
    // and the sink's payload windowId, not by this binding, so playback/display
    // stays correct on reuse. Logged at INFO only as a diagnostic.
    if (s_slot_window_id_[slot_] != window_id) {
      LogInfo(TAG) << "slot[" << slot_ << "] windowId differs on reuse: bound="
                   << s_slot_window_id_[slot_] << " requested=" << window_id
                   << " (platform keeps original; display handled by exported window)";
    }
    // No NDL_MediaUnload() here as a safety net: VideoPlayer always unloads
    // before it is destroyed, and the event of an extra unload could pass for
    // that of the next pipeline.
  }
  return kSlotReady;
}

WebOSPlayer::~WebOSPlayer() {
  leaveSlotQueue();
  if (unloading_) {
    retirePipeline(false);
  }
  if (slot_ >= 0) {
    if (NDL_MediaSetPlayer(slot_) == 0) {
      // Drop the platform event subscription so the callback thread cannot
      // dispatch into a freshly-destroyed instance.
      NDL_MediaUnsubscribeEvents();
      // Unload is skipped: VideoPlayer::Dispose already drove the pipeline to
      // UNLOADED via player_.unload() before releasing this instance.
      // Per-slot platform init is kept alive for the process lifetime and is
      // reused by the next player on this slot, so it is not torn down here.
    }
    releaseSlot();
  }
  std::lock_guard<std::recursive_mutex> autoLock(mutex_);
  if (idle_source_) {
    g_source_destroy(idle_source_);
    idle_source_ = nullptr;
  }
  if (timer_source_) {
    g_source_destroy(timer_source_);
    timer_source_ = nullptr;
  }
  if (unload_source_) {
    g_source_destroy(unload_source_);
    unload_source_ = nullptr;
  }
  cancelRecovery();
  callbacks_.clear();
}

bool WebOSPlayer::load(const std::string& appId,
        const std::string& winId,
        const std::string& uri,
        const std::string& licenseUrl,
        const std::string& drmType,
        const bool use_license_callback,
        const std::string& hint,
        int64_t start_position,
        int max_width,
        int max_height) {
  loadParams_.appId = appId;
  loadParams_.winId = winId;
  loadParams_.uri = uri;
  loadParams_.licenseUrl = licenseUrl;
  loadParams_.drmType = drmType;
  loadParams_.use_license_callback = use_license_callback;
  loadParams_.hint = hint;
  loadParams_.start_position = start_position;
  loadParams_.max_width = max_width;
  loadParams_.max_height = max_height;

  if (state_ != UNLOADED) {
    LogWarn(TAG) <<"currentState is" << stateToString(state_) << ", I will unload pipeline";
    unload(true);
  }
  if (start_position != 0) {
    LogInfo(TAG) <<"load(sartPosition:" << start_position << ")";
  }
  current_ = start_position;
  first_time_ = -1;
  waiting_source_.reset();
  state_ = IN_LOADING;

  // "you should call NDL_MediaLoad only after receiving the unloadCompleted
  // event" ("webOS NDK API Reference Guide" p. 30).
  const SlotResult slot =
      unloading_ || recover_source_ ? kSlotBusy : acquireSlot();
  load_waiting_ = slot == kSlotBusy;
  if (slot == kSlotFailed || (slot == kSlotReady && !startLoad())) {
    state_ = UNLOADED;
    return false;
  }
  delegate_->OnStateChanged(state_);
  return true;
}

// The wait of load() is over, or this player's turn for a slot has come.
void WebOSPlayer::runWaitingLoad() {
  if (!load_waiting_ || unloading_ || recover_source_) {
    return;
  }
  const SlotResult slot = acquireSlot();
  if (slot == kSlotBusy) {
    return;
  }
  load_waiting_ = false;
  if (slot == kSlotFailed || !startLoad()) {
    state_ = UNLOADED;
    delegate_->OnLoadFailed();
  }
}

// The load option this package makes by itself. [hint] is what Create() made of
// the format hint and the low delay mode.
std::string WebOSPlayer::ownPayload(const std::string& hint) const {
  const std::string& appId = loadParams_.appId;
  const std::string& winId = loadParams_.winId;
  const std::string& uri = loadParams_.uri;
  const std::string& licenseUrl = loadParams_.licenseUrl;
  const std::string& drmType = loadParams_.drmType;
  const bool use_license_callback = loadParams_.use_license_callback;
  const int64_t start_position = loadParams_.start_position;
  const int max_width = loadParams_.max_width;
  const int max_height = loadParams_.max_height;

  JsonWriter writer;
  writer.StartObject();
    std::string media_transport_type;
    if (hint.find("MPEG-DASH") != std::string::npos) {
      media_transport_type = "MPEG-DASH";
    } else if (hint.find("HLS") != std::string::npos) {
      media_transport_type = "HLS";
    } else if (hint.find("MSIIS") != std::string::npos) {
      media_transport_type = "MSIIS";
    } else if (uri.find("m3u8") != std::string::npos) {
      media_transport_type = "HLS";
    } else if (uri.find("udp://") != std::string::npos) {
      media_transport_type = "UDP";
    } else if (uri.find("rtp://") != std::string::npos) {
      media_transport_type = "RTP";
    } else if (uri.find("rtsp://") != std::string::npos) {
      media_transport_type = "RTSP";
    }
    if (!media_transport_type.empty()) {
      writer.Key("mediaTransportType");
      writer.String(media_transport_type);
    }

    writer.Key("option");
    writer.StartObject();
      writer.Key("appId");
      writer.String(appId);
      if (hint.find("lowDelayMode") != std::string::npos) {
        writer.Key("lowDelayMode");
        writer.Bool(true);
      }
      if (!winId.empty()) {
        writer.Key("windowId");
        writer.String(winId);
      }
      if (!drmType.empty()) {
        writer.Key("drm");
        writer.StartObject();
        writer.Key("type");
        writer.String(drmType);
        if (!licenseUrl.empty()) {
          writer.Key("licenseUrl");
          writer.String(licenseUrl);
        }
        writer.Key("useLicenseCallback");
        writer.Bool(use_license_callback);
        writer.EndObject();
      }
      // option.transmission.playTime.start, "Start time (millisecond) for
      // resuming media":
      // https://webostv.developer.lge.com/develop/guides/mediaoption-parameter
      if (start_position > 0) {
        writer.Key("transmission");
        writer.StartObject();
          writer.Key("playTime");
          writer.StartObject();
            writer.Key("start");
            writer.Int64(start_position);
          writer.EndObject();
        writer.EndObject();
      }
      if (max_width > 0 && max_height > 0) {
        writeMaxSize(writer, max_width, max_height);
      }
    writer.EndObject();
  writer.EndObject();
  return writer.GetString();
}

// A JValue refers to its value, so what is changed must be a copy.
static pbnjson::JValue copyOrNewObject(const pbnjson::JValue& value) {
  return value.isObject() ? value.duplicate()
                          : pbnjson::JValue(pbnjson::Object());
}

// The app's own load option with the fields that the package adds; empty if the
// hint is not one. The app's "option" takes the place of the package's own.
// Without one the package's own is sent, so that DRM is not lost.
std::string WebOSPlayer::appPayload() const {
  const std::string& winId = loadParams_.winId;
  const int64_t start_position = loadParams_.start_position;

  pbnjson::JValue doc = pbnjson::JDomParser::fromString(loadParams_.hint);
  if (!doc.isObject()) {
    return "";
  }
  doc = doc.duplicate();
  pbnjson::JValue option = copyOrNewObject(doc["option"]);
  if (!doc["option"].isObject()) {
    const std::string text = ownPayload("");
    const pbnjson::JValue own = pbnjson::JDomParser::fromString(text);
    option = copyOrNewObject(own["option"]);
    if (doc["mediaTransportType"].isNull() &&
        own["mediaTransportType"].isString()) {
      doc.put("mediaTransportType", own["mediaTransportType"].duplicate());
    }
  }

  if (!option["appId"].isString()) {
    option.put("appId", pbnjson::JValue(loadParams_.appId));
  }
  if (!winId.empty()) {
    option.put("windowId", pbnjson::JValue(winId));
  }
  // The app's own start is for the first load. A later one goes on where the
  // video was.
  if (start_position > 0 &&
      (loaded_once_ || !option["transmission"].isObject())) {
    pbnjson::JValue transmission = copyOrNewObject(option["transmission"]);
    pbnjson::JValue play_time = copyOrNewObject(transmission["playTime"]);
    play_time.put("start", pbnjson::JValue(start_position));
    transmission.put("playTime", play_time);
    option.put("transmission", transmission);
  }
  if (loadParams_.max_width > 0 && loadParams_.max_height > 0 &&
      !option["adaptiveStreaming"].isObject()) {
    pbnjson::JValue size = pbnjson::Object();
    size.put("maxWidth", pbnjson::JValue(loadParams_.max_width));
    size.put("maxHeight", pbnjson::JValue(loadParams_.max_height));
    option.put("adaptiveStreaming", size);
  }
  doc.put("option", option);

  pbnjson::JGenerator serializer(nullptr);
  std::string payload;
  if (!serializer.toString(doc, pbnjson::JSchema::AllSchema(), payload)) {
    payload.clear();
  }
  // The library stops at a depth of about 127, and still says that it succeeded.
  if (!pbnjson::JDomParser::fromString(payload).isObject()) {
    LogWarn(TAG) << "the app's payload cannot be written as JSON: it is ignored";
    return "";
  }
  return payload;
}

bool WebOSPlayer::startLoad() {
  const std::string& uri = loadParams_.uri;
  const std::string& licenseUrl = loadParams_.licenseUrl;

  std::string payload = appPayload();
  const bool is_payload = !payload.empty();
  if (!is_payload) {
    payload = ownPayload(loadParams_.hint);
  }

  LogInfo(TAG) << "url: " << urlForLog(uri);
  if (is_payload) {
    // The app's own option can hold anything, for example DRM headers.
    LogInfo(TAG) << "payload: from the app, " << payload.size() << " bytes";
  } else {
    std::string shown = payload;
    const size_t license = licenseUrl.empty() ? std::string::npos
                                              : shown.find(licenseUrl);
    if (license != std::string::npos) {
      shown.replace(license, licenseUrl.size(), urlForLog(licenseUrl));
    }
    LogInfo(TAG) << "payload: " << shown;
  }

  // License-callback DRM is handled inside the media pipeline, which matches
  // the license response to its challenge via sessionId/requestId, so no
  // separate DRM init/load is needed here.
  if (NDL_MediaSetPlayer(slot_) != 0) {
    LogError(TAG) << "NDL_MediaSetPlayer(" << slot_ << ") failed";
    return false;
  }
  {
    // Before the call: events can come before it returns.
    std::lock_guard<std::recursive_mutex> autoLock(mutex_);
    pipeline_over_ = false;
    media_id_.clear();  // a new pipeline gets a new id
    seen_ids_.clear();
    old_pipelines_ = s_slot_old_[slot_];
    ++pipeline_;
    pipeline_live_ = true;
  }
  if (NDL_MediaLoadWithOption(uri.c_str(), payload.c_str()) != 0) {
    LogError(TAG) << "NDL_MediaLoadWithOption failed: "
                  << textForLog(platformError());
    std::lock_guard<std::recursive_mutex> autoLock(mutex_);
    ++pipeline_;
    pipeline_live_ = false;
    return false;
  }
  return true;
}

bool WebOSPlayer::unload(bool reset) {
  bool retv = true;
  cancelRecovery();
  if (getPlayed() >= kGoodPlayMs) {
    recoveries_ = 0;
  }
  // The old pipeline's end of stream must not hit the next one.
  if (timer_source_) {
    g_source_destroy(timer_source_);
    timer_source_ = nullptr;
  }
  if (state_ != UNLOADED) {
    if (load_waiting_) {
      load_waiting_ = false;
      leaveSlotQueue();
    } else {
      retv = startUnload();
    }

    // keep visibility_, and live_: the next load is of the same stream
    if (reset) {
      source_known_ = false;
      volume_ = 100;
      current_ = 0;
      duration_ = 0;
      seekable_ = false;
      has_video_ = false;
      has_audio_ = false;
      videoW_ = 0;
      videoH_ = 0;
    }
    speed_ = 1.0;
    audio_out_ = true;
    buffering_ = false;

    state_ = UNLOADED;
    delegate_->OnStateChanged(state_);
  }
  return retv;
}

// Calls NDL_MediaUnload() and starts the wait for its event. The call may
// return before the decoder has let go of the window: the guide has an event
// for the end of the unload ("webOS NDK API Reference Guide" p. 48).
bool WebOSPlayer::startUnload() {
  {
    std::lock_guard<std::recursive_mutex> autoLock(mutex_);
    ++pipeline_;
    pipeline_live_ = false;
  }
  const bool accepted =
      NDL_MediaSetPlayer(slot_) == 0 && NDL_MediaUnload() == 0;
  if (!accepted) {
    LogWarn(TAG) << "NDL_MediaUnload(" << slot_ << ") at "
                 << stateToString(state_) << " failed";
    if (state_ == REMOVED) {
      retirePipeline(false);
      return false;  // The system had already taken the pipeline.
    }
    // The decoder may still run. No event will tell, so take the full time.
  }
  unloading_ = true;
  confirmed_ids_.clear();
  unload_deadline_ = g_get_monotonic_time() + kUnloadTimeoutMs * 1000;
  unload_source_ = attachToGMainLoop([](void* data) -> int {
    WebOSPlayer* self = (WebOSPlayer*)data;
    self->unload_source_ = nullptr;
    self->finishUnload(false);
    return G_SOURCE_REMOVE;
  }, this, kUnloadTimeoutMs);
  return accepted;
}

const WebOSPlayer::OldPipeline* WebOSPlayer::findOld(
    const std::string& media_id) const {
  const auto it = std::find_if(
      old_pipelines_.begin(), old_pipelines_.end(),
      [&](const OldPipeline& p) { return p.media_id == media_id; });
  return it == old_pipelines_.end() ? nullptr : &*it;
}

void WebOSPlayer::noteId(const std::string& media_id, int64_t time) {
  if (media_id.empty()) {
    return;
  }
  std::lock_guard<std::recursive_mutex> autoLock(mutex_);
  for (SeenId& seen : seen_ids_) {
    if (seen.media_id == media_id) {
      seen.time = std::max(seen.time, time);
      return;
    }
  }
  seen_ids_.push_back(SeenId{ media_id, time });
}

// The ids seen since the load that no pipeline before it is known to have.
std::vector<WebOSPlayer::SeenId> WebOSPlayer::newIds() {
  const std::deque<OldPipeline>& old = s_slot_old_[slot_];
  std::lock_guard<std::recursive_mutex> autoLock(mutex_);
  std::vector<SeenId> ids;
  std::copy_if(seen_ids_.begin(), seen_ids_.end(), std::back_inserter(ids),
               [&](const SeenId& seen) {
                 return std::none_of(old.begin(), old.end(),
                                     [&](const OldPipeline& p) {
                                       return p.media_id == seen.media_id;
                                     });
               });
  return ids;
}

// How many earlier pipelines may still show an id nobody has seen, or have
// shown one of newIds(). After kUnknownMs their events are over. But a new id
// that was last seen before that can still be of one of them, and then the
// current pipeline is the one without an id: only once every new id was seen
// again are they all its own.
int WebOSPlayer::unknownPipelines() {
  const int64_t until = s_slot_unknown_until_[slot_];
  if (g_get_monotonic_time() >= until) {
    const std::vector<SeenId> ids = newIds();
    if (std::all_of(ids.begin(), ids.end(), [until](const SeenId& seen) {
          return seen.time >= until;
        })) {
      return 0;
    }
  }
  return s_slot_unknown_[slot_];
}

// The current pipeline is gone, or given up. Remembers every new id: which of
// them is its own does not matter.
void WebOSPlayer::retirePipeline(bool confirmed) {
  if (slot_ < 0) {
    return;
  }
  const std::vector<SeenId> ids = newIds();
  // A pipeline has one id, so what is left never told its own. That can be
  // this one, so its time starts now, also if an earlier one's was running.
  // One that is over has told it.
  const int unknown = confirmed ? 0
                                : unknownPipelines() + (pipeline_over_ ? 0 : 1) -
                                      static_cast<int>(ids.size());
  std::deque<OldPipeline>& old = s_slot_old_[slot_];
  for (const SeenId& seen : ids) {
    old.push_back(OldPipeline{ seen.media_id, !confirmed });
  }
  while (old.size() > kMaxOldPipelines) {
    old.pop_front();
  }
  s_slot_unknown_[slot_] = std::max(unknown, 0);
  if (unknown > 0) {
    s_slot_unknown_until_[slot_] =
        g_get_monotonic_time() + kUnknownMs * 1000;
  }
}

// Every event carries a mediaId ("webOS NDK API Reference Guide" p. 47-49), but
// nothing says which load it belongs to, and the guide does not rule out late
// or repeated events. So this does not guess which id is that of the pipeline
// being unloaded. It counts: the unload is over when as many new ids were seen
// as there are pipelines without a known one, this one included, and every new
// id was confirmed. Otherwise the wait takes its full time. An id of an earlier
// pipeline confirms nothing, also when the platform uses it again.
void WebOSPlayer::onUnloadCompleted(const UnloadCompletedCb& event) {
  if (slot_ < 0) {
    return;  // Late event of the slot that this player could not initialize.
  }
  const std::string& media_id = event.media_id;
  std::deque<OldPipeline>& old = s_slot_old_[slot_];
  const auto it =
      std::find_if(old.begin(), old.end(), [&](const OldPipeline& p) {
        return p.media_id == media_id;
      });
  if (it != old.end()) {
    LogInfo(TAG) << "slot[" << slot_ << "] unloadCompleted of an old mediaId";
    it->pending = false;
    return;
  }
  if (media_id.empty()) {
    // Counts only on a platform that never sends an id.
    if (unloading_ && old.empty() && newIds().empty() &&
        unknownPipelines() == 0) {
      finishUnload(true);
    }
    return;
  }
  noteId(media_id, event.time);
  const int unknown = unknownPipelines();
  if (!unloading_) {
    if (unknown == 0 && pipeline_live_) {
      // No earlier pipeline is left that it can be of: the system took the
      // current one, and its error 600 is on the way. The unload still takes
      // its time if the platform accepts it. That is rare, and the window is
      // worth more than 3 s.
      pipeline_over_ = true;
    }
    old.push_back(OldPipeline{ media_id, false });
    s_slot_unknown_[slot_] = std::max(unknown - 1, 0);
    return;
  }
  confirmed_ids_.push_back(media_id);
  const std::vector<SeenId> ids = newIds();
  if (static_cast<int>(ids.size()) > unknown &&
      std::all_of(ids.begin(), ids.end(), [this](const SeenId& seen) {
        return std::find(confirmed_ids_.begin(), confirmed_ids_.end(),
                         seen.media_id) != confirmed_ids_.end();
      })) {
    finishUnload(true);
  } else {
    LogInfo(TAG) << "slot[" << slot_
                 << "] unloadCompleted, but not surely of this pipeline";
  }
}

void WebOSPlayer::finishUnload(bool confirmed) {
  if (confirmed) {
    LogInfo(TAG) << "slot[" << slot_ << "] unloadCompleted, "
                 << (g_get_monotonic_time() - unload_deadline_) / 1000 +
                        kUnloadTimeoutMs
                 << " ms after NDL_MediaUnload() returned";
  } else {
    LogWarn(TAG) << "slot[" << slot_ << "] no unloadCompleted in time";
  }
  // Before the callbacks below, which can start the next load.
  retirePipeline(confirmed);
  if (unload_source_) {
    g_source_destroy(unload_source_);
    unload_source_ = nullptr;
  }
  unloading_ = false;
  delegate_->OnUnloadCompleted();
  runWaitingLoad();
}

void WebOSPlayer::waitForUnload() {
  while (unloading_) {
    std::optional<UnloadCompletedCb> event;
    bool timeout = false;
    {
      std::unique_lock<std::recursive_mutex> lock(mutex_);
      auto it = callbacks_.begin();
      while (it != callbacks_.end() &&
             !std::holds_alternative<UnloadCompletedCb>(it->cb)) {
        ++it;
      }
      if (it != callbacks_.end()) {
        event = std::get<UnloadCompletedCb>(it->cb);
        callbacks_.erase(it);
      } else {
        const int64_t left = unload_deadline_ - g_get_monotonic_time();
        timeout = left <= 0;
        if (!timeout) {
          unload_event_.wait_for(lock, std::chrono::microseconds(left));
        }
      }
    }
    if (event) {
      onUnloadCompleted(*event);
    } else if (timeout) {
      finishUnload(false);
    }
  }
}

bool WebOSPlayer::play() {
  if (state_ == UNLOADED ||
      state_ == IN_LOADING ||
      state_ == REMOVED) {
    return true;
  }

  if (slot_ < 0 || NDL_MediaSetPlayer(slot_) != 0 || NDL_MediaPlay() != 0) {
    LogWarn(TAG) << "NDL_MediaPlay(" << slot_ << ") at "
                 << stateToString(state_) << " failed";
    return false;
  }
  return true;
}

bool WebOSPlayer::setPlayRate(double playRate,bool audioOut) {
  if (playRate == speed_ &&
      audioOut == audio_out_) {
    return true;
  }
  LogInfo(TAG) << "setPlayRate(" << playRate << ", audioOut:" << audioOut << ")";

  if (state_ == UNLOADED ||
      state_ == IN_LOADING ||
      state_ == REMOVED) {
    speed_ = playRate;  // For execLoadCompleted().
    audio_out_ = audioOut;
    return true;
  }
  const bool failed = slot_ < 0 || NDL_MediaSetPlayer(slot_) != 0
      || NDL_MediaSetPlaybackRate(playRate) != 0;
  dropConfirmedSpeeds();
  speed_changes_.push_back({ g_get_monotonic_time(), failed });
  if (failed) {
    LogWarn(TAG) << "NDL_MediaSetPlaybackRate(" << playRate << ") at "
                 << stateToString(state_) << " failed";
    return false;
  }
  previous_speed_ = speed_;
  speed_ = playRate;
  audio_out_ = audioOut;
  // audio_out_ is preserved on the plugin side; the platform's playback-rate
  // API takes a rate only, so the audio-output toggle has no platform call.
  return true;
}

void WebOSPlayer::dropConfirmedSpeeds() {
  const gint64 since = g_get_monotonic_time() - kSpeedConfirmMs * 1000;
  speed_changes_.erase(
      std::remove_if(speed_changes_.begin(), speed_changes_.end(),
                     [since](const SpeedChange& c) { return c.time < since; }),
      speed_changes_.end());
}

// Error 701, which does not say which change it is about.
void WebOSPlayer::onSpeedRefused() {
  if (speed_ == 1.0 || speed_changes_.empty()) {
    return;  // Normal speed always works; or each change had its 701.
  }
  const SpeedChange last = speed_changes_.back();
  dropConfirmedSpeeds();
  const double refused = speed_;
  if (speed_changes_.size() > 1) {
    // Nobody knows what the TV plays at now. All sides go to 1.0.
    speed_ = previous_speed_ = 1.0;
    speed_changes_.push_back({ g_get_monotonic_time(), false });
    if (slot_ < 0 || NDL_MediaSetPlayer(slot_) != 0
        || NDL_MediaSetPlaybackRate(1.0) != 0) {
      LogWarn(TAG) << "NDL_MediaSetPlaybackRate(1) after error 701 failed";
    }
  } else {
    speed_changes_.clear();
    if (last.failed) {
      return;  // That call has failed already, and the speed stayed.
    }
    speed_ = previous_speed_;
  }
  delegate_->OnSpeedRefused(refused, speed_);
}

bool WebOSPlayer::selectTrack(const std::string& type, int64_t trackIndex) {
  if (state_ == UNLOADED ||
      state_ == IN_LOADING ||
      state_ == REMOVED) {
    return false;
  }
  LogInfo(TAG) << "selectTrack(" << type << ", " << trackIndex << ") state=" << state_;
  if (slot_ < 0 || NDL_MediaSetPlayer(slot_) != 0) {
    LogWarn(TAG) << "selectTrack: NDL_MediaSetPlayer failed";
    return false;
  }
  bool result = (NDL_MediaSelectTrack(type.c_str(),
                                      static_cast<int>(trackIndex)) == 0);
  LogInfo(TAG) << "selectTrack result=" << result;
  return result;
}

// Shared by the calls below: checks the state and selects the slot, which must
// be done before every NDL call. [name] and the error are for the log; the
// value is not logged, as a subtitle URL can carry a token.
template <typename Call>
std::string WebOSPlayer::callSubtitle(const char* name, Call call) {
  std::string error;
  if (state_ == UNLOADED ||
      state_ == IN_LOADING ||
      state_ == REMOVED) {
    error = "the pipeline is not loaded";
  } else if (slot_ < 0 || NDL_MediaSetPlayer(slot_) != 0) {
    error = "NDL_MediaSetPlayer failed";
  } else if (call() != 0) {
    error = platformError();
  }
  if (error.empty()) {
    LogInfo(TAG) << name << " done";
    return error;
  }
  LogWarn(TAG) << name << " at " << stateToString(state_)
               << " failed: " << textForLog(error);
  return std::string(name) + ": " + error;
}

std::string WebOSPlayer::setSubtitleEnable(bool enable) {
  return callSubtitle("setSubtitleEnable", [&] {
    return NDL_MediaSetSubtitleEnable(enable);
  });
}

std::string WebOSPlayer::setSubtitleSync(int64_t offset) {
  return callSubtitle("setSubtitleSync", [&] {
    return NDL_MediaSetSubtitleSync(static_cast<int>(offset));
  });
}

std::string WebOSPlayer::setSubtitleColor(const std::string& color) {
  return callSubtitle("setSubtitleColor", [&] {
    return NDL_MediaSetSubtitleColor(color.c_str());
  });
}

std::string WebOSPlayer::setSubtitleFontSize(int size) {
  return callSubtitle("setSubtitleFontSize", [&] {
    return NDL_MediaSetSubtitleFontSize(size);
  });
}

std::string WebOSPlayer::setSubtitlePosition(int position) {
  return callSubtitle("setSubtitlePosition", [&] {
    return NDL_MediaSetSubtitlePosition(position);
  });
}

std::string WebOSPlayer::setSubtitleEncoding(const std::string& encoding) {
  return callSubtitle("setSubtitleEncoding", [&] {
    return NDL_MediaSetSubtitleEncoding(encoding.c_str());
  });
}

std::string WebOSPlayer::setSubtitleSource(
    const std::string& url, const std::string& preferred_encodings) {
  return callSubtitle("setSubtitleSource", [&] {
    return NDL_MediaSetSubtitleSource(url.c_str(),
                                      preferred_encodings.c_str());
  });
}

bool WebOSPlayer::pause() {
  if (state_ == UNLOADED ||
      state_ == IN_LOADING ||
      state_ == REMOVED) {
    return true;
  }

  if (slot_ < 0 || NDL_MediaSetPlayer(slot_) != 0 || NDL_MediaPause() != 0) {
    LogWarn(TAG) << "NDL_MediaPause(" << slot_ << ") at "
                 << stateToString(state_) << " failed";
    return false;
  }
  return true;
}

bool WebOSPlayer::seek(int64_t position,bool update_position) {
  if (!seekable_ && position != 0) {
    LogInfo(TAG) << "can't seek, because it's not a seakable contents";
    return false;
  }
  if (state_ == UNLOADED ||
      state_ == IN_LOADING ||
      state_ == REMOVED) {
    return false;
  }
  if (slot_ < 0 || NDL_MediaSetPlayer(slot_) != 0
      || NDL_MediaSeekTo(position) != 0) {
    LogWarn(TAG) << "NDL_MediaSeekTo(" << position << ") at "
                 << stateToString(state_) << " failed";
    return false;
  }
  // What the seek skips was not played.
  if (getPlayed() >= kGoodPlayMs) {
    recoveries_ = 0;
  }
  first_time_ = -1;
  if (update_position) {
    current_ = position;
  }
  return true;
}

bool WebOSPlayer::setVolume(int32_t volume) {
  // Per-stream volume / mute is not exposed by the platform's C API surface.
  // Record the requested value for state consistency and return success so
  // the Dart-side controller does not see a transport error; the method
  // handler in the plugin layer responds NotImplemented on direct calls.
  if (volume == volume_) {
    return true;
  }
  LogWarn(TAG) << "setVolume(" << volume
               << ") not supported on this platform";
  volume_ = volume;
  return true;
}

bool WebOSPlayer::notifyVisibility(bool visibility) {
  visibility_ = visibility;

  // Video-plane visibility is owned by the exported window
  // (webos/exported_windows) and the compositor, not by this plugin: on
  // background the player is also paused (unless background-run) and the app
  // surface is hidden, so nothing is shown. Keep visibility_ for state only.
  return true;
}

bool WebOSPlayer::setDrmOperation(const std::string& systemId,
                                 const std::string& drmData,
                                 const std::string& drmMsgType,
                                 const std::string& service,
                                 const std::string& sessionId,
                                 int32_t requestId,
                                 const std::string& kid) {

  LogInfo(TAG) << "setDrmOperation called:"
               << " systemId=" << systemId
               << ", msgType=" << drmMsgType
               << ", sessionId=" << sessionId
               << ", requestId=" << requestId;

  // Encode license data to base64 before sending
  gchar* encoded_drm_data = g_base64_encode((const guchar*)drmData.c_str(),
                                            drmData.length());
  std::string base64_drm_data(encoded_drm_data);
  g_free(encoded_drm_data);

  LogInfo(TAG) << "  license data: " << drmData.length() << " bytes";

  // Route the license response through this slot's media pipeline so it can be
  // matched to the originating challenge via sessionId/requestId.
  // NDL_MediaSetDrmOperation requires NDL_MediaSetPlayer to select the slot first.
  if (slot_ < 0 || NDL_MediaSetPlayer(slot_) != 0) {
    LogError(TAG) << "setDrmOperation: NDL_MediaSetPlayer(" << slot_
                  << ") failed";
    return false;
  }
  if (NDL_MediaSetDrmOperation(systemId.c_str(), base64_drm_data.c_str(),
                               drmMsgType.c_str(), service.c_str(),
                               kid.c_str(), sessionId.c_str(),
                               requestId) != 0) {
    LogError(TAG) << "NDL_MediaSetDrmOperation failed: "
                  << textForLog(platformError());
    return false;
  }
  return true;
}

void WebOSPlayer::handleEvent(const std::string& event_json) {
  pbnjson::JValue obj = pbnjson::JDomParser::fromString(event_json);
  if (!obj.isObject()) {
    logHiddenEvent(TAG, slot_, "not JSON", event_json.size());
  } else if (!obj["drmEncrypted"].isNull()) {
    logHiddenEvent(TAG, slot_, "drmEncrypted", event_json.size());
  } else {
    logEvent(TAG, slot_, event_json);  // slot table locked
  }
  if (obj.isNull() || !obj.isObject()) {
    return;
  }

  std::lock_guard<std::recursive_mutex> autoLock(mutex_);

  // "webOS NDK API Reference Guide" p. 48.
  if (!obj["unloadCompleted"].isNull()) {
    pbnjson::JValue id = obj["unloadCompleted"]["mediaId"];
    pushCallback(UnloadCompletedCb{ id.isString() ? id.asString() : "",
                                    g_get_monotonic_time() });
    unload_event_.notify_all();
    return;
  }
  if (!pipeline_live_) {
    return;  // A late event of the pipeline that was unloaded.
  }

  // Every platform event nests the pipeline id: {"loadCompleted":{"mediaId":"_x"}}.
  for (auto kv : obj.children()) {
    pbnjson::JValue body = kv.second;
    if (body.isObject() && body["mediaId"].isString()) {
      const std::string id = body["mediaId"].asString();
      noteId(id, g_get_monotonic_time());
      if (const OldPipeline* old = findOld(id)) {
        // Of an earlier pipeline, or the platform uses its id again: LG does
        // not rule that out, and such a load must play. Once this pipeline has
        // an id, one with another id is late. Before that, sourceInfo and
        // videoInfo show that a load uses the id again. "loadCompleted" and
        // "error" do so only if the old unload was confirmed: else they may be
        // late, and would end this load. So a load with the id of an
        // unconfirmed pipeline that fails before sourceInfo goes unnoticed.
        if (!media_id_.empty()) {
          if (media_id_ != id) {
            return;
          }
        } else if (!obj["drmEncrypted"].isNull()) {
          // Without its licence a load would never go on. It does not show
          // whose id this is.
          break;
        } else if (obj["sourceInfo"].isNull() && obj["videoInfo"].isNull() &&
                   (old->pending || (obj["loadCompleted"].isNull() &&
                                     obj["error"].isNull()))) {
          return;
        }
      }
      media_id_ = id;
      break;
    }
  }

  if (!obj["loadCompleted"].isNull()) {
    pushCallback(BasicCb{ kTypeLoadCompleted });
  } else if (!obj["playing"].isNull()) {
    pushCallback(BasicCb{ kTypePlaying });
  } else if (!obj["paused"].isNull()) {
    pushCallback(BasicCb{ kTypePaused });
  } else if (!obj["seekDone"].isNull()) {
    first_time_ = -1;
    pushCallback(BasicCb{ kTypeSeekDone });
  } else if (!obj["bufferingStart"].isNull()) {
    pushCallback(BasicCb{ kTypeBufferingStart });
  } else if (!obj["bufferingEnd"].isNull()) {
    pushCallback(BasicCb{ kTypeBufferingEnd });
  } else if (!obj["endOfStream"].isNull()) {
    pushCallback(BasicCb{ kTypeEndOfStream });
  } else if (!obj["currentTime"].isNull()) {
    pbnjson::JValue ct = obj["currentTime"];
    int64_t t = 0;
    if (ct["currentTime"].isNumber()) {
      ct["currentTime"].asNumber(t);
    } else {
      ct.asNumber(t);
    }
    if (current_ != t) {
      current_ = t;
    }
    if (first_time_ < 0) {
      first_time_ = t;
    }
  } else if (!obj["sourceInfo"].isNull()) {
    pbnjson::JValue src = obj["sourceInfo"];
    // Without programInfo it is one that tells nothing yet: execSourceInfo().
    pbnjson::JValue progs = src["programInfo"];
    pbnjson::JValue p0;
    if (progs.isArray() && progs.arraySize() > 0) {
      p0 = progs[0];
    }
    int64_t num_video = 0, num_audio = 0;
    if (p0["numVideoTracks"].isNumber()) p0["numVideoTracks"].asNumber(num_video);
    if (p0["numAudioTracks"].isNumber()) p0["numAudioTracks"].asNumber(num_audio);

    SourceInfoCb cb = { {}, {}, parseDuration(p0["duration"]),
                        num_video > 0, num_audio > 0, {}, {}, {} };
    if (src["seekable"].isBoolean()) {
      cb.seekable = src["seekable"].asBool();
    }
    if (src["trickable"].isBoolean()) {
      cb.trickable = src["trickable"].asBool();
    }
    // audioTrackInfo / subtitleTrackInfo arrive nested in programInfo[0];
    // mirror them onto the callback so the Flutter layer can present
    // track-selection UI.
    pbnjson::JValue audio_tracks = p0["audioTrackInfo"];
    if (audio_tracks.isArray()) {
      for (ssize_t i = 0; i < audio_tracks.arraySize(); ++i) {
        pbnjson::JValue t = audio_tracks[i];
        AudioTrackInfoCb track = { "", 0 };
        if (t["language"].isString()) track.language = t["language"].asString();
        int64_t id = 0;
        if (t["trackId"].isNumber()) {
          t["trackId"].asNumber(id);
          track.trackId = static_cast<int>(id);
        }
        cb.audio_tracks.push_back(track);
      }
    }
    pbnjson::JValue sub_tracks = p0["subtitleTrackInfo"];
    if (sub_tracks.isArray()) {
      for (ssize_t i = 0; i < sub_tracks.arraySize(); ++i) {
        pbnjson::JValue t = sub_tracks[i];
        SubtitleTrackInfoCb track = { "", 0 };
        if (t["language"].isString()) track.language = t["language"].asString();
        int64_t id = 0;
        if (t["trackId"].isNumber()) {
          t["trackId"].asNumber(id);
          track.trackId = static_cast<int>(id);
        }
        cb.subtitle_tracks.push_back(track);
      }
    }
    // Dart passes the position in this list to NDL_MediaSelectTrack. That is
    // unconfirmed: NDL_media.h calls the argument "index of each type info",
    // but the guide (p. 36) "Unique ID of the track to be selected", and the
    // documented entries carry no id.
    pbnjson::JValue video_tracks = p0["videoTrackInfo"];
    if (video_tracks.isArray()) {
      for (ssize_t i = 0; i < video_tracks.arraySize(); ++i) {
        cb.video_tracks.push_back(parseVideoTrack(video_tracks[i]));
      }
    }
    pushCallback(cb);
  } else if (!obj["videoInfo"].isNull()) {
    pushCallback(parseVideoTrack(obj["videoInfo"]));
  } else if (!obj["error"].isNull()) {
    pbnjson::JValue err = obj["error"];
    int64_t code = 0;
    std::string text;
    if (err["errorCode"].isNumber()) {
      err["errorCode"].asNumber(code);
    } else if (err["errorCode"].isString()) {
      // "errorCode" : string ("webOS NDK API Reference Guide" p. 49).
      code = g_ascii_strtoll(err["errorCode"].asString().c_str(), nullptr, 10);
    }
    if (err["errorText"].isString()) {
      text = err["errorText"].asString();
    }
    pushCallback(ErrorCb{ code, text });
  } else if (!obj["drmEncrypted"].isNull()) {
    // DRM-encrypted challenges are forwarded as JSON events on the same
    // subscribe-events channel as playback events.
    pbnjson::JValue d = obj["drmEncrypted"];
    DrmEncryptedCb cb = { "", "", "", "", "", "", 0 };
    if (d["systemId"].isString())   cb.systemId   = d["systemId"].asString();
    if (d["service"].isString())    cb.service    = d["service"].asString();
    if (d["key"].isString())        cb.key        = d["key"].asString();
    if (d["sessionId"].isString())  cb.sessionId  = d["sessionId"].asString();
    if (d["drmMsgType"].isString()) cb.drmMsgType = d["drmMsgType"].asString();
    if (d["drmData"].isString())    cb.drmData    = d["drmData"].asString();
    if (d["requestId"].isNumber()) {
      int64_t r = 0;
      d["requestId"].asNumber(r);
      cb.requestId = static_cast<int32_t>(r);
    }
    pushCallback(cb);
  }
}

void WebOSPlayer::execLoadCompleted() {
  state_ = LOADED;
  loaded_once_ = true;
  if (waiting_source_) {
    // No other one comes: "sourceInfo" is "generated before the loadCompleted
    // event" ("webOS NDK API Reference Guide" p. 47).
    SourceInfoCb info = std::move(*waiting_source_);
    waiting_source_.reset();
    useSourceInfo(std::move(info));
    if (live_) {
      current_ = 0;  // Not the start position; the platform tells the time.
    }
  } else if (!source_known_) {
    LogWarn(TAG) << "loadCompleted without a sourceInfo";
  }

  notifyVisibility(visibility_);
  // Volume/mute is not restored here: it is not exposed by the platform C API,
  // and setVolume() keeps the plugin-side state record without a platform call.
  // A new pipeline plays at 1.0.
  const double speed = speed_;
  speed_ = previous_speed_ = 1.0;
  speed_changes_.clear();
  if (!setPlayRate(speed, audio_out_)) {
    delegate_->OnSpeedRefused(speed, speed_);
  }
  delegate_->OnStateChanged(LOADED);
}

void WebOSPlayer::execPlaying() {
  state_ = PLAYING;
  delegate_->OnStateChanged(PLAYING);
}

void WebOSPlayer::execPaused() {
  state_ = PAUSED;
  delegate_->OnStateChanged(PAUSED);
}

void WebOSPlayer::execSeekDone() {
  delegate_->OnSeekCompleted();
}

void WebOSPlayer::execBufferingStart() {
  if (buffering_) {
    return;
  }
  buffering_ = true;
  delegate_->OnBufferingStart();
}

void WebOSPlayer::execBufferingEnd() {
  if (!buffering_) {
    return;
  }
  buffering_ = false;
  delegate_->OnBufferingEnd();
}

void WebOSPlayer::execEndOfStream() {
  state_ = EOS;
  if (!live_) {
    current_ = duration_;
  }
  delegate_->OnStateChanged(EOS);
  delegate_->OnPlayCompleted();
}

void WebOSPlayer::execError(int64_t code, const std::string& text) {
  LogInfo(TAG) << "onError("  << code << "," << textForLog(text) << ") at " << stateToString(state_);

  // Ignore Seek error
  if (code == MediaPipelineStatus::SMP_SEEK_FAILURE) {
  }
  // "Failed to call the NDL_MediaSetPlaybackRate method" ("webOS NDK API
  // Reference Guide" p. 49). LG does not say whether the call fails too.
  else if (code == MediaPipelineStatus::SMP_SETPLAYRATE_FAILURE) {
    if (state_ != IN_LOADING) {
      onSpeedRefused();
    }
  }
  // resource was removed by webOS policy.
  else if (code == MediaPipelineStatus::SMP_RM_RELATED_ERROR) {
    state_ = REMOVED;
    delegate_->OnStateChanged(REMOVED);
  }
  // LG does not say what is left of the pipeline then. A new one goes on where
  // this one was; a live stream goes on where the TV starts it.
  else if (code == MediaPipelineStatus::SMP_MEDIA_API_PLAYING_ERROR) {
    loadParams_.start_position = delegate_->OnRecover();
    recover(code, text);
  }
  // Notify error
  else {
    delegate_->OnError(code, text);
  }
}

// Loads the stream again, which unloads the failed pipeline first and waits for
// that. After too many attempts in a row it reports the error instead.
void WebOSPlayer::recover(int64_t code, const std::string& text) {
  // Keeps what is known of the stream, so that a seek is still accepted.
  unload(false);
  if (recoveries_ >= kMaxRecoveries) {
    delegate_->OnError(code, text);
    return;
  }
  if (recoveries_ > 0) {
    // load() and runWaitingLoad() wait for it; unload() cancels it.
    recover_source_ = attachToGMainLoop([](void* data) -> int {
      WebOSPlayer* self = (WebOSPlayer*)data;
      self->recover_source_ = nullptr;
      self->runWaitingLoad();
      return G_SOURCE_REMOVE;
    }, this, kRecoverDelayMs << (recoveries_ - 1));
  }
  ++recoveries_;
  const LoadParams params = loadParams_;
  if (!load(params.appId, params.winId, params.uri, params.licenseUrl,
            params.drmType, params.use_license_callback, params.hint,
            params.start_position, params.max_width, params.max_height)) {
    delegate_->OnError(code, text);
  }
}

void WebOSPlayer::cancelRecovery() {
  if (recover_source_) {
    g_source_destroy(recover_source_);
    recover_source_ = nullptr;
  }
}

bool WebOSPlayer::isNetworkError(int64_t code) {
  switch (code) {
    case SMP_NETWORK_ERROR:
    case SMP_HLS_SERVER_ERROR_302:
    case SMP_HLS_SERVER_ERROR_404:
    case SMP_HLS_SERVER_ERROR_503:
    case SMP_HLS_SERVER_ERROR_504:
      return true;
    default:
      return false;
  }
}

void WebOSPlayer::execDrmEncrypted(const DrmEncryptedCb& info) {
  LogInfo(TAG) << "execDrmEncrypted: systemId=" << info.systemId
               << ", sessionId=" << info.sessionId
               << ", drmData size=" << info.drmData.size();

  if (!loadParams_.use_license_callback) {
    return;  // The platform asks the licence server itself.
  }
  if (info.drmData.empty()) {
    LogWarn(TAG) << "Empty DRM data — skipping challenge processing";
    return;
  }
  VideoPlayer* video_player_instance = static_cast<VideoPlayer*>(delegate_);
  if (!video_player_instance) {
    LogError(TAG) << "Failed to cast delegate to VideoPlayer instance";
    return;
  }
  DrmManager* drm_manager = video_player_instance->GetDrmManager();
  if (!drm_manager) {
    LogError(TAG) << "DrmManager instance is null";
    return;
  }
  drm_manager->processChallenge(info);
}

int64_t WebOSPlayer::getPlayed() {
  const int64_t first = first_time_;
  return first < 0 ? 0 : std::max<int64_t>(current_ - first, 0);
}

// The platform may send a sourceInfo without a duration, even without tracks,
// before the real one. LG does not say how a live stream shows itself, but a
// sourceInfo comes before "loadCompleted" ("webOS NDK API Reference Guide"
// p. 47). So one without a duration waits for a better one until then; if none
// came, the stream has no duration, which is what this plugin calls live.
void WebOSPlayer::execSourceInfo(const SourceInfoCb& info) {
  if (info.duration == 0 && source_known_ && state_ != IN_LOADING) {
    return;  // Tells less than the one before it.
  }
  if (info.duration == 0 && state_ == IN_LOADING) {
    if (!waiting_source_ || info.has_video || info.has_audio) {
      waiting_source_ = info;
    }
    return;
  }
  waiting_source_.reset();
  useSourceInfo(info);
}

void WebOSPlayer::useSourceInfo(SourceInfoCb info) {
  if (info.duration == 0 && duration_ > 0) {
    // Known from a better one, or from an earlier load of the same stream.
    info.duration = duration_;
    if (!info.has_video && !info.has_audio) {
      delegate_->OnInitialized();
      return;
    }
  }
  source_known_ = true;
  live_ = info.duration == 0;
  seekable_ = info.seekable.value_or(true);
  seekable_info_ = info.seekable;
  trickable_info_ = info.trickable;
  duration_ = info.duration;
  has_video_ = info.has_video;
  has_audio_ = info.has_audio;
  audio_tracks_ = info.audio_tracks;
  subtitle_tracks_ = info.subtitle_tracks;
  video_tracks_ = info.video_tracks;

  LogInfo(TAG) << "WH[" << videoW_ << "," << videoH_ << "],duration: "
    << duration_/1000 << ",live:" << live_ << ",seekable:" << seekable_
    << ",trickable:"
    << (trickable_info_ ? (*trickable_info_ ? "1" : "0") : "not sent")
    << ",hasAudio:" << has_audio_ << ",hasVideo:" << has_video_;

  delegate_->OnInitialized();
}

void WebOSPlayer::execVideoInfo(const VideoTrackInfoCb& info) {
  const int w = info.width.value_or(0);
  const int h = info.height.value_or(0);
  if (w > 0 && h > 0 && (w != videoW_ || h != videoH_)) {
    videoW_ = w;
    videoH_ = h;
    // Before sourceInfo there is nothing to tell: OnInitialized() reads it.
    if (source_known_) {
      delegate_->OnVideoSizeChanged();
    }
  }
  if (info == video_info_) {
    return;
  }
  video_info_ = info;
  delegate_->OnVideoInfoChanged();
}

void WebOSPlayer::pushCallback(CallbackVariant cb) {
  std::lock_guard<std::recursive_mutex> autoLock(mutex_);
  callbacks_.push_back({ pipeline_, std::move(cb) });

  if (idle_source_ == nullptr) {
    idle_source_ = attachToGMainLoop([](void* data) -> int {
      WebOSPlayer* self = (WebOSPlayer*)data;
      self->popCallbacks();
      return G_SOURCE_REMOVE;
    }, this);
  }
}

void WebOSPlayer::popCallbacks() {
  std::vector<QueuedCallback> callbacks;
  {
    std::lock_guard<std::recursive_mutex> autoLock(mutex_);
    idle_source_ = nullptr;
    std::swap(callbacks_, callbacks);
  }

  for (auto& queued : callbacks) {
    CallbackVariant& cb = queued.cb;
    if (auto unload_cb = std::get_if<UnloadCompletedCb>(&cb)) {
      onUnloadCompleted(*unload_cb);
      continue;
    }
    // Looked up for each one: the one before may have unloaded the pipeline.
    if (queued.pipeline != pipeline_) {
      continue;
    }
    if (auto basic_cb = std::get_if<BasicCb>(&cb)) {
      switch (basic_cb->type) {
        case kTypeLoadCompleted:  execLoadCompleted(); break;
        case kTypePlaying:        execPlaying(); break;
        case kTypePaused:         execPaused(); break;
        case kTypeSeekDone:       execSeekDone(); break;
        case kTypeBufferingStart: execBufferingStart(); break;
        case kTypeBufferingEnd:   execBufferingEnd(); break;
        case kTypeEndOfStream:
          if (state_ != UNLOADED && state_ != IN_LOADING) {
          const int64_t MAX_WAIT = 1000;
          if (timer_source_) {
            g_source_destroy(timer_source_);
          }
          timer_source_ = attachToGMainLoop([](void* data) -> int {
            WebOSPlayer* self = (WebOSPlayer*)data;
            self->timer_source_ = nullptr;
            self->execEndOfStream();
            return G_SOURCE_REMOVE;
          }, this, std::min<int64_t>(duration_ - current_, MAX_WAIT));
          }
          break;
        default: break;
      }
    } else if (auto error_cb = std::get_if<ErrorCb>(&cb)) {
      execError(error_cb->code, error_cb->text);
    } else if (auto info = std::get_if<SourceInfoCb>(&cb)) {
      execSourceInfo(*info);
    } else if (auto video_info = std::get_if<VideoTrackInfoCb>(&cb)) {
      execVideoInfo(*video_info);
    } else if (auto drm_cb = std::get_if<DrmEncryptedCb>(&cb)) {
      execDrmEncrypted(*drm_cb);
    }
  }
}

GSource* WebOSPlayer::attachToGMainLoop(GMainLoopCallback cb, void* data, int64_t msec) {
  GSource* src = (msec > 0) ?  g_timeout_source_new(msec) : g_idle_source_new();
  g_source_set_callback(src,cb,data,NULL);
  g_source_attach(src,s_main_context_);
  g_source_unref(src);
  return src;
}

std::string WebOSPlayer::getMediaId() {
  std::lock_guard<std::recursive_mutex> autoLock(mutex_);
  return media_id_;
}

std::string WebOSPlayer::stateToString(int state) {
  std::string name = "UNKNOWN";

  if (state == UNLOADED) name = "UNLOADED";
  else if (state == IN_LOADING) name = "IN_LOADING";
  else if (state == LOADED) name = "LOADED";
  else if (state == PLAYING) name = "PLAYING";
  else if (state == PAUSED) name = "PAUSED";
  else if (state == EOS) name = "EOF";
  else if (state == REMOVED) name = "REMOVED";

  return name;
}

