// SPDX-FileCopyrightText: Copyright 2023 LG Electronics Inc.
// SPDX-License-Identifier: BSD-3-Clause

#include "include/astraplay_webos/webos_video_player_plugin.h"

#include <algorithm>
#include <pbnjson.hpp>
#include "video_player_plugin.h"
#include "video_player.h"
#include "log.h"

#ifdef TAG
#undef TAG
#endif
#define TAG "VideoPlayerPlugin::"

static constexpr char kSendScreenSaverStatusMethodName[] = "screenSaverStatus";
static constexpr char kSendAppLifecycleStateMethodName[] = "appLifecycleState";

void VideoPlayerPlugin::RegisterWithRegistrar(
    flutter::PluginRegistrar *registrar,
    FlutterDesktopViewRef view) {
  auto plugin = std::make_unique<VideoPlayerPlugin>(registrar, view);
  registrar->AddPlugin(std::move(plugin));
}

VideoPlayerPlugin::VideoPlayerPlugin(
    flutter::PluginRegistrar *registrar,
    FlutterDesktopViewRef view)
: plugin_registrar_(registrar) {
  std::string app_id = ::getenv("FLUTTER_APP_ID");

  bool webos_app = (app_id.find("com.webos.") == 0) ? true : false;
  if (webos_app) {
    std::string path = ::getenv("FLUTTER_BUNDLE_PATH");
    path += "/appinfo.json";
    pbnjson::JValue doc = pbnjson::JDomParser::fromFile(path.c_str());

    background_run_ = doc["enableBackgroundRun"].isBoolean()
                    ? doc["enableBackgroundRun"].asBool()
                    : false;

    bool pig_screensaver = doc["enablePigScreenSaver"].isBoolean()
                         ? doc["enablePigScreenSaver"].asBool()
                         : true;
    if (!pig_screensaver) {
      FlutterDesktopViewAddListener(
        view,
        kSendScreenSaverStatusMethodName,
        std::bind(&VideoPlayerPlugin::handleScreenSaver, this, std::placeholders::_1));
    }
  }
  FlutterDesktopViewAddListener(
    view,
    kSendAppLifecycleStateMethodName,
    std::bind(&VideoPlayerPlugin::handleAppLifecycle, this, std::placeholders::_1));

  // aux method channel
  aux_channel_ = std::make_unique<flutter::MethodChannel<flutter::EncodableValue>>(
                   registrar->messenger(),
                   "videoplayer_webos",
                   &flutter::StandardMethodCodec::GetInstance());

  aux_channel_->SetMethodCallHandler(
          [this](const auto &call, auto result) {
    handleAuxChannel(call, std::move(result));
  });

  startLogForward(this, [this](const std::vector<std::string>& lines,
                               std::function<void()> done) {
    flutter::EncodableList list(lines.begin(), lines.end());
    aux_channel_->InvokeMethod(
        "log", std::make_unique<flutter::EncodableValue>(std::move(list)),
        std::make_unique<
            flutter::MethodResultFunctions<flutter::EncodableValue>>(
            [done](const flutter::EncodableValue*) { done(); },
            [done](const std::string&, const std::string&,
                   const flutter::EncodableValue*) { done(); },
            [done] { done(); }));
  });

  // aux event channel
  aux_event_channel_ = std::make_unique<flutter::EventChannel<flutter::EncodableValue>>(
                         registrar->messenger(),
                         "webos/video_player/events",
                          &flutter::StandardMethodCodec::GetInstance());

  auto handler = std::make_unique<
      flutter::StreamHandlerFunctions<flutter::EncodableValue>>(
      [&](const flutter::EncodableValue *arguments,
          std::unique_ptr<flutter::EventSink<>> &&events)
          -> std::unique_ptr<flutter::StreamHandlerError<>> {
        LogDebug(TAG) << "event channel connected";
        aux_event_sink_ = std::move(events);
        return nullptr;
      },
      [&](const flutter::EncodableValue *arguments)
          -> std::unique_ptr<flutter::StreamHandlerError<>> {
        aux_event_sink_ = nullptr;
        return nullptr;
      });
  aux_event_channel_->SetStreamHandler(std::move(handler));

  WebOsVideoPlayerApi::SetUp(registrar->messenger(), this);
}

VideoPlayer* VideoPlayerPlugin::getVideoPlayer(int64_t textureId) {
  auto it = players_.find(textureId);
  if (it != players_.end()) {
    return it->second.get();
  }
  return nullptr;
}

VideoPlayer* VideoPlayerPlugin::findVideoPlayer(int64_t textureId) {
  auto it = disposed_players_.find(textureId);
  if (it != disposed_players_.end()) {
    return it->second.get();
  }
  return getVideoPlayer(textureId);
}

VideoPlayer* VideoPlayerPlugin::getTopVideoPlayer() {
  size_t size = create_history_.size();
  if (size == 0) {
    return nullptr;
  }
  return getVideoPlayer(create_history_[size-1]);
}

bool VideoPlayerPlugin::IsTopAndResumed(int64_t texture_id) {
  if (lifecycle_state_ != "AppLifecycleState.resumed") {
    return false;
  }

  VideoPlayer* top = getTopVideoPlayer();
  VideoPlayer* player = getVideoPlayer(texture_id);
  if (!top || !player) {
    return false;
  }
  return top == player;
}

void VideoPlayerPlugin::handleAuxChannel(
    const flutter::MethodCall<
        flutter::EncodableValue> &method_call,
    std::unique_ptr<flutter::MethodResult<flutter::EncodableValue>>
        result) {
  const auto& method = method_call.method_name();
  const auto& arguments = *method_call.arguments();
  if (method.compare("unload") == 0) {
    int64_t texture_id = LookupEncodableMapLong(arguments, "textureId");
    // Dart destroys the window on this reply. So it waits, also for a player
    // that an error has disposed.
    std::shared_ptr<flutter::MethodResult<flutter::EncodableValue>> reply =
        std::move(result);
    VideoPlayer* player = findVideoPlayer(texture_id);
    if (player) {
      LogInfo(TAG) << "Unload(" << texture_id << ")";
      player->Unload();
      player->WhenUnloaded([reply] { reply->Success(); });
    } else {
      reply->Success();
    }
  } else if (method.compare("verboseLogging") == 0) {
    setVerboseLogging(LookupEncodableMap<bool>(arguments, "enabled"));
    result->Success();
  } else if (method.compare("giveUp") == 0) {
    VideoPlayer* player =
        getVideoPlayer(LookupEncodableMapLong(arguments, "textureId"));
    if (player) {
      player->GiveUp();
    }
    result->Success();
  } else if (method.compare("reload") == 0) {
    int64_t texture_id = LookupEncodableMapLong(arguments, "textureId");
    std::string window_id = LookupEncodableMap<std::string>(arguments, "windowId");
    VideoPlayer* player = getVideoPlayer(texture_id);
    if (!player) {
      result->Error("reload_failed", "Player not found.");
      return;
    }
    LogInfo(TAG) << "Reload("
                 << texture_id << ","
                 << window_id << ")";
    if (player->Reload(window_id)) {
      result->Success();
    } else {
      result->Error("reload_failed", "The pipeline did not load.");
    }
  } else {
    LogWarn(TAG) << "unexpected method is called: " << method;
    result->NotImplemented();
  }
}

void VideoPlayerPlugin::handleScreenSaver(const std::string& response) {
  pbnjson::JValue doc = pbnjson::JDomParser::fromString(response);
  bool screen_saver = doc["screensaver"].asBool();
  if (screen_saver == screen_saver_) {
    return;
  }

  screen_saver_ = screen_saver;
  LogInfo(TAG) << "handleScreenSaver(" << screen_saver << ")";
  if (screen_saver) {
    paused_by_screen_savers_.clear();
  }

  // A copy: Play() disposes a player whose reload is refused, which erases it
  // from the history.
  const std::vector<int64_t> ids = create_history_;
  for (int64_t textureId : ids) {
    VideoPlayer* player = getVideoPlayer(textureId);
    if (player == nullptr) {
      continue;
    }
    if (screen_saver) {
      if (player->IsPlaying()) {
        player->Pause();
        player->OnPlayingStateChanged(false);
        paused_by_screen_savers_[textureId] = true;
      }
    } else {
      if (paused_by_screen_savers_.find(textureId) !=
          paused_by_screen_savers_.end()) {
        paused_by_screen_savers_.erase(textureId);
        player->Play();
        if (getVideoPlayer(textureId)) {
          player->OnPlayingStateChanged(true);
        }
      }
    }
  }
}

void VideoPlayerPlugin::handleAppLifecycle(const std::string& lifecycle) {
  lifecycle_state_ = lifecycle;

  if (aux_event_sink_) {
    LogDebug(TAG) << "send " << lifecycle;
    flutter::EncodableMap result = {
        {flutter::EncodableValue("event"),
         flutter::EncodableValue("appLifecycleState")},
        {flutter::EncodableValue("state"),
         flutter::EncodableValue(lifecycle)},
      };
    aux_event_sink_->Success(flutter::EncodableValue(result));
  }
  if (lifecycle == "AppLifecycleState.resumed") {
    // A copy: see below.
    const std::vector<int64_t> ids = create_history_;
    for (int64_t id : ids) {
      VideoPlayer* player = getVideoPlayer(id);
      if (!player || !player->IsRemovedAtPlaying()) {
        continue;
      }
      if (id == ids.back()) {
        player->Play();
      } else {
        player->StayRemoved();
      }
    }
  }

  bool visibility = visibility_;
  if (lifecycle == "AppLifecycleState.inactive" ||
      lifecycle == "AppLifecycleState.resumed") {
    visibility = true;
  } else if (lifecycle == "AppLifecycleState.paused") {
    visibility = false;
  }
  if (visibility_ == visibility) {
    return;
  }

  visibility_ = visibility;
  LogInfo(TAG) << "visibility: " << visibility;
  if (!visibility) {
    forced_pauses_.clear();
  }

  // A copy: Play() disposes a player whose reload is refused, which erases it
  // from the history.
  const std::vector<int64_t> ids = create_history_;
  for (int64_t textureId : ids) {
    VideoPlayer* player = getVideoPlayer(textureId);
    if (player == nullptr) {
      continue;
    }
    player->SetVisibility(visibility);

    if (visibility) {
      if (forced_pauses_.find(textureId) != forced_pauses_.end()) {
        forced_pauses_.erase(textureId);
        player->Play();
      }
    } else if (!background_run_) {
      if (player->IsPlaying()) {
        player->Pause();
        forced_pauses_[textureId] = true;
      }
    }
  }
}

void VideoPlayerPlugin::OnVideoPlayerError(int64_t texture_id) {
  dispose(texture_id);
}

VideoPlayerPlugin::~VideoPlayerPlugin() {
  // First: Dart and the channel may be on their way out already.
  stopLogForward(this);
  disposeAllPlayers();
  // The engine goes down and its windows with it, so the pipelines must have
  // let go of them now. The main loop has ended (LG's runner destroys the
  // engine after it), so nothing else would wait. All unloads have started:
  // together this takes one timeout at most.
  for (auto& entry : disposed_players_) {
    entry.second->WaitForUnload();
  }
  if (destroy_source_) {
    // Its callback would use this plugin after it is gone.
    g_source_destroy(destroy_source_);
    destroy_source_ = nullptr;
  }
}

void VideoPlayerPlugin::disposeAllPlayers() {
  std::vector<int64_t> ids = create_history_;
  for (int64_t& id : ids) {
    dispose(id);
  }
}

std::optional<FlutterError> VideoPlayerPlugin::Initialize() {
  disposeAllPlayers();
  return std::nullopt;
}

ErrorOr<TextureMessage> VideoPlayerPlugin::Create(
    const CreateMessage &msg) {
  std::string uri;
  std::string payload;
  int32_t drm_type = 0;
  std::string license_server_url;
  bool use_license_callback = false;
  if (msg.asset() && !msg.asset()->empty()) {
    std::string content = *msg.asset();
    std::string assets_path = ::getenv("FLUTTER_ASSETS_PATH");

    uri = "file://" + assets_path + "/" + headTrimmer(content);
  } else if (msg.uri() && !msg.uri()->empty()) {
    uri = *msg.uri();
    std::string content = headTrimmer(uri);
    if (content.size() != uri.size()) {
      uri = "file:///" + content;
    }
    auto& http = msg.http_headers();
    payload = LookupEncodableMap<std::string>(flutter::EncodableValue(http), "payload");
    LogDebug(TAG) << "payload " << payload.size() << " bytes";
    if (!payload.empty() &&
        !pbnjson::JDomParser::fromString(payload).isObject()) {
      LogWarn(TAG) << "the app's payload is not a JSON object: using the "
                      "package's own load option";
      payload.clear();
    }
    const flutter::EncodableMap *drm_configs = msg.drm_configs();
    if (drm_configs)
    {
      auto iter = drm_configs->find(flutter::EncodableValue("drmType"));
      if (iter != drm_configs->end()) {
        if (std::holds_alternative<int32_t>(iter->second)) {
          drm_type = std::get<int32_t>(iter->second);
        }
      }
      iter = drm_configs->find(flutter::EncodableValue("licenseServerUrl"));
      if (iter != drm_configs->end()) {
        if (std::holds_alternative<std::string>(iter->second)) {
          license_server_url = std::get<std::string>(iter->second);
        }
      }
      iter = drm_configs->find(flutter::EncodableValue("useLicenseCallback"));
      if (iter != drm_configs->end()) {
        if (std::holds_alternative<bool>(iter->second)) {
          use_license_callback = std::get<bool>(iter->second);
        }
      }
    }
  } else {
    return flutterErrorInternal("Invalid argument", "Either asset or uri must be set.");
  }

  std::string hint;
  if (msg.format_hint() && !msg.format_hint()->empty()) {
    std::string format_hint = *msg.format_hint();
    if (format_hint.find("hls") != std::string::npos) {
      hint = "HLS";
    } else if (format_hint.find("dash") != std::string::npos) {
      hint = "MPEG-DASH";
    } else if (format_hint.find("ss") != std::string::npos) {
      hint = "MSIIS";
    }
    LogInfo(TAG) << "format_hint " << format_hint;
  }

  if (msg.low_delay_mode() && *msg.low_delay_mode()) {
    // WebOSPlayer::startLoad() searches the hint for this word. The app's own
    // load option, if there is one, takes the place of the hint.
    hint += " lowDelayMode";
  }

  std::string window_id;
  if (msg.window_id() && !msg.window_id()->empty()) {
    window_id = *msg.window_id();
  }

  int max_width =
      msg.max_video_width() ? static_cast<int>(*msg.max_video_width()) : 0;
  int max_height =
      msg.max_video_height() ? static_cast<int>(*msg.max_video_height()) : 0;
  const int64_t start_position =
      msg.start_position() ? std::max<int64_t>(*msg.start_position(), 0) : 0;
  const bool retry_network_errors =
      msg.retry_network_errors() && *msg.retry_network_errors();

  // Before the player is made: its constructor takes a slot and loads.
  makeRoom();

  int64_t texture_id = 0;
  auto player = std::make_unique<VideoPlayer>(this,
                                              visibility_,
                                              window_id,
                                              uri,
                                              drm_type,
                                              license_server_url,
                                              use_license_callback,
                                              !payload.empty() ? payload : hint,
                                              max_width,
                                              max_height,
                                              start_position,
                                              retry_network_errors);
  texture_id = player->GetTextureId();
  players_[texture_id] = std::move(player);
  historyAdd(texture_id);

  LogInfo(TAG) << "Create(" << window_id << "," << texture_id << "," << urlForLog(uri) << ")";
  LogInfo(TAG) << players_.size() << " players are running";
  TextureMessage result(texture_id);
  return result;
}

void VideoPlayerPlugin::dispose(int64_t texture_id,
                                std::function<void()> done) {
  if (players_.find(texture_id) == players_.end()) {
    // It may have disposed itself after an error and still be unloading.
    VideoPlayer* disposed = findVideoPlayer(texture_id);
    if (done && disposed) {
      disposed->WhenUnloaded(done);
    } else if (done) {
      done();
    }
  } else {
    VideoPlayer* pplayer = players_[texture_id].get();
    disposed_players_[texture_id] = std::move(players_[texture_id]);
    players_.erase(texture_id);
    historyErase(texture_id);

    // The reply lets Dart destroy the exported window, so it waits until the
    // pipeline has let go of it (upstream issue #4). The player lives as long:
    // it keeps its slot, and the slot its event subscription.
    pplayer->Dispose();
    pplayer->WhenUnloaded([this, done, texture_id]() {
      if (done) done();
      disposed_texture_ids_.push_back(texture_id);

      if (destroy_source_ == nullptr) {
        destroy_source_ = WebOSPlayer::attachToGMainLoop([](void* data) -> int {
          VideoPlayerPlugin* self = static_cast<VideoPlayerPlugin*>(data);
          self->destroy_source_ = nullptr;
          self->destroyDisposedPlayers();
          return G_SOURCE_REMOVE;
        }, this);
      }
    });
  }

  paused_by_screen_savers_.erase(texture_id);
  forced_pauses_.erase(texture_id);
}

void VideoPlayerPlugin::destroyDisposedPlayers() {
  // Destroying a player can re-enter its dispose callback; never iterate the
  // member vector while that may happen.
  std::vector<int64_t> ids;
  ids.swap(disposed_texture_ids_);
  for (int64_t texture_id : ids) {
    disposed_players_.erase(texture_id);
  }
}

// Makes sure the new player gets one of the WebOSPlayer::kMaxSlots pipeline
// slots. The oldest players are disposed with an error. A player holds its slot
// until its unload is over and it is destroyed; the new one is created at once
// and its load waits for that. Those that are already unloaded are destroyed
// here instead of on the next main loop turn, so nothing waits for them.
void VideoPlayerPlugin::makeRoom() {
  while (create_history_.size() >=
         static_cast<size_t>(WebOSPlayer::kMaxSlots)) {
    int64_t texture_id = create_history_.front();
    VideoPlayer* player = getVideoPlayer(texture_id);
    if (player) {
      player->OnError(VideoPlayer::ERROR_PLUGIN, "num of pipelines");
      // Without a listener the error alone does not dispose it.
      dispose(texture_id);
    }
    historyErase(texture_id);
  }
  destroyDisposedPlayers();
}

void VideoPlayerPlugin::Dispose(
    const TextureMessage &msg,
    std::function<void(std::optional<FlutterError> reply)> result) {
  int64_t texture_id = msg.texture_id();
  LogInfo(TAG) << "Dispose(" << texture_id << ")";

  dispose(texture_id, [result, texture_id]() {
    LogInfo(TAG) << "Disposed(" << texture_id << ")";
    result(std::nullopt);
  });
  LogInfo(TAG) << players_.size() << " players are running";
}

std::optional<FlutterError> VideoPlayerPlugin::SetLooping(
    const LoopingMessage &msg) {
  LogDebug(TAG) << "SetLooping(" << msg.texture_id() << "," << msg.is_looping() << ")";

  int64_t texture_id = msg.texture_id();
  VideoPlayer* player = getVideoPlayer(texture_id);
  if (player) {
    player->SetLooping(msg.is_looping());
    return std::nullopt;
  }
  return flutterErrorInternal("Invalid argument", "Player not found.");
}

std::optional<FlutterError> VideoPlayerPlugin::SetVolume(
    const VolumeMessage &msg) {
  LogDebug(TAG) << "SetVolume(" << msg.texture_id() << "," << msg.volume() << ")";
  // Mute is applied from Dart through the media server (StreamAudio).
  return std::nullopt;
}

std::optional<FlutterError> VideoPlayerPlugin::SetPlaybackSpeed(
    const PlaybackSpeedMessage &msg) {
  LogDebug(TAG) << "SetPlayerbackSpeed(" << msg.texture_id() << "," << msg.speed() << ")";

  int64_t texture_id = msg.texture_id();
  VideoPlayer* player = getVideoPlayer(texture_id);
  if (player) {
    if (!player->SetPlaybackSpeed(msg.speed())) {
      return flutterErrorInternal("speed_failed",
                                  "The platform refused the playback speed.");
    }
    return std::nullopt;
  }
  return flutterErrorInternal("Invalid argument", "Player not found.");
}

std::optional<FlutterError> VideoPlayerPlugin::Play(
    const TextureMessage &msg) {
  LogDebug(TAG) << "Play(" << msg.texture_id() << ")";

  int64_t texture_id = msg.texture_id();
  VideoPlayer* player = getVideoPlayer(texture_id);
  if (player) {
    player->Play();
    return std::nullopt;
  }
  return flutterErrorInternal("Invalid argument", "Player not found.");
}

std::optional<FlutterError> VideoPlayerPlugin::Pause(
    const TextureMessage &msg) {
  LogDebug(TAG) << "Pause(" << msg.texture_id() << ")";

  int64_t texture_id = msg.texture_id();
  VideoPlayer* player = getVideoPlayer(texture_id);
  if (player) {
    if (!visibility_ && player->IsPlaying()) {
      forced_pauses_[texture_id] = true;
      LogDebug(TAG) << "forced_pause(" << texture_id << ") by video_player_plugin";
    }
    player->Pause();
    return std::nullopt;
  }
  return flutterErrorInternal("Invalid argument", "Player not found.");
}

ErrorOr<PositionMessage> VideoPlayerPlugin::Position(
    const TextureMessage &msg) {
  int64_t texture_id = msg.texture_id();
  VideoPlayer* player = getVideoPlayer(texture_id);
  if (player) {
    int64_t position = player->GetPosition();
    PositionMessage result(texture_id, position);
    return result;
  }
  return flutterErrorInternal("Invalid argument", "Player not found.");
}

void VideoPlayerPlugin::SeekTo(
    const PositionMessage &msg,
    std::function<void(std::optional<FlutterError> reply)> result) {
  LogDebug(TAG) << "SeekTo(" << msg.texture_id() << "," << msg.position() << ")";

  int64_t texture_id = msg.texture_id();
  VideoPlayer* player = getVideoPlayer(texture_id);
  if (player) {
    player->Seek(msg.position());
    result(std::nullopt);
    return;
  }
  result(flutterErrorInternal("Invalid argument", "Player not found."));
}

std::optional<FlutterError> VideoPlayerPlugin::SetMixWithOthers(
    const MixWithOthersMessage &msg) {
  LogInfo(TAG) << "SetMixWithOthers(" << msg.mix_with_others() << ")";
  return flutterErrorInternal(
      "unsupported",
      "Mixing playback with other audio is not supported on this platform.");
}

std::optional<FlutterError> VideoPlayerPlugin::SelectTrack(const TrackMessage &msg) {
  LogInfo(TAG) << "SelectTrack called: type=" << msg.track_type() << ", index=" << msg.track_index() << ", textureId=" << msg.texture_id();
  VideoPlayer* player = getVideoPlayer(msg.texture_id());
  if (player) {
    // Dart remembers what succeeded, so a refusal must reach it.
    if (!player->SelectTrack(msg.track_type(), msg.track_index())) {
      return flutterErrorInternal("select_failed",
                                  "The platform refused the " + msg.track_type() +
                                      " track.");
    }
    return std::nullopt;
  }
  return flutterErrorInternal("Invalid argument", "Player not found.");
}

std::optional<FlutterError> VideoPlayerPlugin::SetSubtitleEnable(const SubtitleEnableMessage &msg) {
  LogInfo(TAG) << "SetSubtitleEnable called: enable=" << msg.enable() << ", textureId=" << msg.texture_id();
  VideoPlayer* player = getVideoPlayer(msg.texture_id());
  if (player) {
    std::string error = player->SetSubtitleEnable(msg.enable());
    if (!error.empty()) {
      return flutterErrorInternal("subtitle_failed", error);
    }
    return std::nullopt;
  }
  return flutterErrorInternal("Invalid argument", "Player not found.");
}

std::optional<FlutterError> VideoPlayerPlugin::SetSubtitleSync(const SubtitleSyncMessage &msg) {
  LogInfo(TAG) << "SetSubtitleSync called: offset=" << msg.offset() << ", textureId=" << msg.texture_id();
  VideoPlayer* player = getVideoPlayer(msg.texture_id());
  if (player) {
    std::string error = player->SetSubtitleSync(msg.offset());
    if (!error.empty()) {
      return flutterErrorInternal("subtitle_failed", error);
    }
    return std::nullopt;
  }
  return flutterErrorInternal("Invalid argument", "Player not found.");
}

// Applies every field that is set, also after one failed, and reports all
// failures. Dart remembers the style and sends it again after every load.
std::optional<FlutterError> VideoPlayerPlugin::SetSubtitleStyle(const SubtitleStyleMessage &msg) {
  VideoPlayer* player = getVideoPlayer(msg.texture_id());
  if (!player) {
    return flutterErrorInternal("Invalid argument", "Player not found.");
  }
  std::string errors;
  auto add = [&errors](const std::string& error) {
    if (!errors.empty() && !error.empty()) errors += "; ";
    errors += error;
  };
  if (msg.color()) add(player->SetSubtitleColor(*msg.color()));
  if (msg.font_size()) add(player->SetSubtitleFontSize(*msg.font_size()));
  if (msg.position()) add(player->SetSubtitlePosition(*msg.position()));
  if (msg.encoding()) add(player->SetSubtitleEncoding(*msg.encoding()));
  if (!errors.empty()) {
    return flutterErrorInternal("subtitle_failed", errors);
  }
  return std::nullopt;
}

std::optional<FlutterError> VideoPlayerPlugin::SetSubtitleSource(const SubtitleSourceMessage &msg) {
  VideoPlayer* player = getVideoPlayer(msg.texture_id());
  if (!player) {
    return flutterErrorInternal("Invalid argument", "Player not found.");
  }
  // LG does not say whether preferredEncodings may be left out. An empty
  // string is safe to pass; a null pointer might not be.
  std::string error = player->SetSubtitleSource(
      msg.url(), msg.preferred_encodings() ? *msg.preferred_encodings() : "");
  if (!error.empty()) {
    return flutterErrorInternal("subtitle_failed", error);
  }
  return std::nullopt;
}

FlutterError VideoPlayerPlugin::flutterErrorInternal(const std::string& code, const std::string& message) {
  LogError(TAG) << code << " " << textForLog(message);
  return FlutterError(code,message);
}

// Path utils...
std::string VideoPlayerPlugin::headTrimmer(const std::string& path) {
  std::string str = path;

  if (0 == str.find("/")) {
    str = str.substr(1,str.size());
  } else if (0 == path.find("./")) {
    str = str.substr(2,str.size());
  }
  return str;
}

void VideoPlayerPlugin::historyAdd(int64_t texture_id) {
  create_history_.push_back(texture_id);
}

void VideoPlayerPlugin::historyErase(int64_t texture_id) {
  for (auto it = create_history_.begin(); it != create_history_.end(); ++it) {
    if (*it == texture_id) {
      create_history_.erase(it);
      break;
    }
  }
}

void VideoPlayerPlugin::historyClear() {
  create_history_.clear();
}

void WebosVideoPlayerPluginRegisterWithRegistrar(FlutterDesktopPluginRegistrarRef registrar) {
  VideoPlayerPlugin::RegisterWithRegistrar(
      flutter::PluginRegistrarManager::GetInstance()
         ->GetRegistrar<flutter::PluginRegistrar>(registrar),
      FlutterDesktopPluginRegistrarGetView(registrar));
}
