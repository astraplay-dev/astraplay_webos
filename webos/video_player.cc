// SPDX-FileCopyrightText: Copyright 2023 LG Electronics Inc.
// SPDX-License-Identifier: BSD-3-Clause

#include "video_player_plugin.h"
#include "video_player.h"
#include "log.h"
#include "drm_manager.h"
#include <flutter/event_stream_handler_functions.h>
#include <flutter/standard_method_codec.h>

#include <algorithm>

#ifdef TAG
#undef TAG
#endif
#define TAG "VideoPlayer::"

// Only the fields the platform reported; Dart reads a missing one as unknown.
static flutter::EncodableMap EncodeVideoTrack(
    const WebOSPlayer::VideoTrackInfoCb& track) {
  flutter::EncodableMap map;
  if (track.width) {
    map[flutter::EncodableValue("width")] = flutter::EncodableValue(*track.width);
  }
  if (track.height) {
    map[flutter::EncodableValue("height")] = flutter::EncodableValue(*track.height);
  }
  if (track.bitrate) {
    map[flutter::EncodableValue("bitrate")] = flutter::EncodableValue(*track.bitrate);
  }
  if (track.frame_rate) {
    map[flutter::EncodableValue("frameRate")] =
        flutter::EncodableValue(*track.frame_rate);
  }
  if (track.codec) {
    map[flutter::EncodableValue("codec")] = flutter::EncodableValue(*track.codec);
  }
  return map;
}

VideoPlayer::VideoPlayer(VideoPlayerPlugin* plugin,
        const bool visibility,
        const std::string& window_id,
        const std::string& uri,
        int drm_type,
        const std::string &license_server_url,
        bool use_license_callback,
        const std::string& hint,
        int max_width,
        int max_height,
        int64_t start_position,
        bool retry_network_errors)
    : plugin_(plugin)
    , window_id_(window_id)
    , uri_(uri)
    , drm_type_(drm_type)
    , license_server_url_(license_server_url)
    , use_license_callback_(use_license_callback)
    , hint_(hint)
    , max_width_(max_width)
    , max_height_(max_height)
    , retry_network_errors_(retry_network_errors)
    , player_(this, window_id) {
  SetVisibility(visibility);
  app_id_ = ::getenv("FLUTTER_APP_ID");

  static int64_t s_texture_id = 0;
  ++s_texture_id;
  if (s_texture_id < 0) {
    s_texture_id = 1;
  }
  texture_id_ = s_texture_id;
  SetUpEventChannel(plugin_->PluginRegistrar()->messenger());

  seek_position_ = start_position;
  LoadPipeline(start_position);
  LogInfo(TAG) << "Created(" << texture_id_ << ", " << urlForLog(uri_) << ")";
}

VideoPlayer::~VideoPlayer() {
  LogInfo(TAG) << "Destroyed(" << texture_id_ << ")";
  if (buffering_timeout_source_) {
    g_source_destroy(buffering_timeout_source_);
    buffering_timeout_source_ = nullptr;
  }
  if (load_timeout_source_) {
    g_source_destroy(load_timeout_source_);
    load_timeout_source_ = nullptr;
  }
  if (event_channel_) {
    event_channel_->SetStreamHandler(nullptr);
  }
  Unload();
}

void VideoPlayer::Unload() {
  LogInfo(TAG) << "Unload(" << texture_id_ << ", " << window_id_ << ")";
  KeepPosition();
  removed_ = true;
  removed_at_playing_ = false;
  reload_ = false;
  buffering_ = false;
  if (buffering_timeout_source_) {
    // Its "bufferingEnd" is about the pipeline that goes.
    g_source_destroy(buffering_timeout_source_);
    buffering_timeout_source_ = nullptr;
  }
  CancelSourceInfoWait();
  window_id_.clear();

  player_.unload();
}

bool VideoPlayer::Reload(const std::string& window_id) {
  LogInfo(TAG) << "Reload(" << texture_id_ << ", " << window_id << ")";
  if (removed_at_playing_) {
    OnPlayingStateChanged(request_play_);
  }
  removed_ = false;
  removed_at_playing_ = false;
  reload_ = true;
  window_id_ = window_id;

  return LoadPipeline(seek_position_);
}

// Shared by the first load and every reload. A failure is reported like any
// other player error, which also ends the buffering state.
bool VideoPlayer::LoadPipeline(int64_t start_position) {
  if (!IsValidWindowId()) {
    reload_ = false;
    OnError(ERROR_WINID, "invalid windowId");
    return false;
  }
  if (!SetDrm(app_id_, drm_type_, license_server_url_)) {
    LogInfo(TAG) << "no drm info";
  }
  SetNetworkBuffering();
  if (!player_.load(app_id_, window_id_, uri_,
                    drm_type_ != 0 ? drm_manager_->getLicenseUrl() : "",
                    drm_type_ != 0 ? drm_manager_->getDrmType() : "",
                    use_license_callback_,
                    hint_, start_position, max_width_, max_height_)) {
    OnLoadFailed();
    return false;
  }
  return true;
}

void VideoPlayer::OnLoadFailed() {
  reload_ = false;
  OnError(ERROR_LOAD, "load failed");
}

// Before an unload: where the next load starts, which is the position Dart
// sees. A pipeline that has not got to where it was told to start may report
// an earlier time. A seek that never reached the pipeline wins over its
// position. Once unloaded, seek_position_ is already right, and Seek() may
// have moved it.
void VideoPlayer::KeepPosition() {
  if (player_.isLive()) {
    // The old position may be gone from a live stream by then.
    seek_position_ = 0;
  } else if (!removed_ && !seek_pending_) {
    seek_position_ = GetPosition();
  }
  seek_pending_ = false;
}

void VideoPlayer::Play() {
  request_play_ = true;
  if (uri_.empty()) {
    return;
  }
  if (reload_ || !IsValidWindowId()) {
    return;
  }
  if (removed_ || (player_.isLive() &&
                   player_.getState() == WebOSPlayer::EOS)) {
    // An ended live stream has nothing left to play, and LG does not say what
    // NDL_MediaPlay() does then.
    Reload(window_id_);
  } else {
    player_.play();
  }
}

void VideoPlayer::Pause() {
  request_play_ = false;
  removed_at_playing_ = false;
  if (uri_.empty()) {
    return;
  }
  if (removed_ || reload_ || !IsValidWindowId()) {
    return;
  }

  player_.pause();
}

void VideoPlayer::StayRemoved() {
  removed_at_playing_ = false;
  if (request_play_) {
    request_play_ = false;
    OnPlayingStateChanged(false);
  }
}

void VideoPlayer::SetLooping(bool is_looping) {
  looping_ = is_looping;
}

void VideoPlayer::SetVolume(double volume) {
  player_.setVolume(volume*100);
}

bool VideoPlayer::SetPlaybackSpeed(double speed) {
  return player_.setPlayRate(speed, true);
}

bool VideoPlayer::SelectTrack(const std::string& type, int64_t index) {
  return player_.selectTrack(type, index);
}

std::string VideoPlayer::SetSubtitleEnable(bool enable) {
  return player_.setSubtitleEnable(enable);
}

std::string VideoPlayer::SetSubtitleSync(int64_t offset) {
  return player_.setSubtitleSync(offset);
}

std::string VideoPlayer::SetSubtitleColor(const std::string& color) {
  return player_.setSubtitleColor(color);
}

std::string VideoPlayer::SetSubtitleFontSize(int64_t size) {
  return player_.setSubtitleFontSize(static_cast<int>(size));
}

std::string VideoPlayer::SetSubtitlePosition(int64_t position) {
  return player_.setSubtitlePosition(static_cast<int>(position));
}

std::string VideoPlayer::SetSubtitleEncoding(const std::string& encoding) {
  return player_.setSubtitleEncoding(encoding);
}

std::string VideoPlayer::SetSubtitleSource(
    const std::string& url, const std::string& preferred_encodings) {
  return player_.setSubtitleSource(url, preferred_encodings);
}

// Dart's controller keeps the duration it was first told. For a stream that was
// live then, that is 100 years, and a rewind after the end starts from there.
// While the duration is not known, isSeekable() is false and Seek() drops it.
int64_t VideoPlayer::LimitToDuration(int64_t position) {
  const int64_t duration = player_.getDuration();
  return duration > 0 ? std::min(position, duration) : position;
}

void VideoPlayer::Seek(int64_t position) {
  if (!player_.isSeekable()) {
    return;
  }
  const bool loading =
      reload_ || player_.getState() == WebOSPlayer::IN_LOADING;

  if (player_.isLive()) {
    // seek_position_ stays 0: nothing may bring a live stream to a position
    // that is gone. Dart sends none; this one crossed "initialized".
    return;
  }
  position = LimitToDuration(position);
  if (loading) {
    // OnStateChanged(LOADED) performs it.
    seek_position_ = position;
    seek_pending_ = true;
  } else if (removed_ || position == player_.getCurrentPosition()) {
    seek_position_ = position;
  } else if (player_.seek(position, true)) {
    seek_position_ = position;
  }
}

int64_t VideoPlayer::GetPosition() {
  if (removed_ || seek_pending_) {
    return seek_position_;
  }
  int64_t position = player_.getCurrentPosition();
  return std::max(seek_position_, position);
}

void VideoPlayer::Dispose() {
  disposed_ = true;
  is_initialized_ = false;
  event_sink_ = nullptr;
  // The stream handler is removed in the destructor, not here: Dispose() can
  // run inside that handler's own onListen (a pending error flushed by
  // FlushPendingEvents() disposes the player), and removing it there would
  // destroy the handler while it runs.
  Unload();
}

void VideoPlayer::WhenUnloaded(std::function<void()> done) {
  if (player_.isUnloading()) {
    unloaded_cbs_.push_back(std::move(done));
  } else {
    done();
  }
}

void VideoPlayer::OnUnloadCompleted() {
  LogInfo(TAG) << "OnUnloadCompleted(" << texture_id_ << ")";
  std::vector<std::function<void()>> callbacks;
  callbacks.swap(unloaded_cbs_);
  for (auto& done : callbacks) {
    done();
  }
}

void VideoPlayer::SetUpEventChannel(flutter::BinaryMessenger *messenger) {
  std::string name =
      "flutter.io/videoPlayer/videoEvents" + std::to_string(texture_id_);
  auto channel =
      std::make_unique<flutter::EventChannel<flutter::EncodableValue>>(
          messenger, name, &flutter::StandardMethodCodec::GetInstance());
  // SetStreamHandler be called after player_prepare,
  // because initialized event will be send in listen function of event channel
  auto handler = std::make_unique<
      flutter::StreamHandlerFunctions<flutter::EncodableValue>>(
      [&](const flutter::EncodableValue *arguments,
          std::unique_ptr<flutter::EventSink<>> &&events)
          -> std::unique_ptr<flutter::StreamHandlerError<>> {
        event_sink_ = std::move(events);
        FlushPendingEvents();
        return nullptr;
      },
      [&](const flutter::EncodableValue *arguments)
          -> std::unique_ptr<flutter::StreamHandlerError<>> {
        event_sink_ = nullptr;
        return nullptr;
      });
  channel->SetStreamHandler(std::move(handler));

  event_channel_ = std::move(channel);
}

bool VideoPlayer::IsValidWindowId() {
  if (window_id_.empty()) {
    return false;
  }
  if (window_id_ == "invalid") {
    return false;
  }
  return true;
}

void VideoPlayer::SetNetworkBuffering() {
  if (uri_.find("file:///") != 0) {
    OnBufferingStart();
  }
}

void VideoPlayer::SetVisibility(bool visibility) {
  player_.notifyVisibility(visibility);
}

void VideoPlayer::OnPlayingStateChanged(bool playing) {
  LogDebug(TAG) << "OnPlayingStateChanged(" << texture_id_
                << ", " << playing
                << ")";

  flutter::EncodableMap result = {{flutter::EncodableValue("event"),
                                   flutter::EncodableValue("isPlayingStateUpdate")},
                                   {flutter::EncodableValue("isPlaying"),
                                   flutter::EncodableValue(playing)}};
  PushEvent(flutter::EncodableValue(result));
}

void VideoPlayer::OnStateChanged(int state) {
  if (disposed_) {
    return;
  }

  LogInfo(TAG) << "OnStateChanged("
                   << texture_id_
                   << "," << player_.stateToString(state) << ")";
  switch (state) {
    case WebOSPlayer::LOADED:
      reload_ = false;
      PushMediaId();
      if (!is_initialized_) {
        WaitForSourceInfo();
      }
      if (request_play_) {
        player_.play();
      }
      if (seek_pending_) {
        // After play(), the order of LG's NDL_MediaSeekTo example ("webOS NDK
        // API Reference Guide" p. 31-32).
        seek_pending_ = false;
        if (!player_.seek(seek_position_, true)) {
          seek_position_ = player_.getCurrentPosition();
        }
      }
      if (!buffering_) {
        PushLoaded();
      }
      break;

    case WebOSPlayer::REMOVED:
      KeepPosition();
      removed_ = true;
      removed_at_playing_ = request_play_;
      reload_ = false;
      buffering_ = false;

      // An app that is leaving the screen takes its pipelines down itself in a
      // moment. Dart still sees this one playing, and brings it back that way;
      // told of a pause now, it would come back paused.
      if (request_play_ && !plugin_->IsLeaving()) {
        request_play_ = false;
        OnPlayingStateChanged(false);
      }
      player_.unload();

      if (plugin_->IsTopAndResumed(texture_id_) &&
          removed_at_playing_) {
        Play();
      }
      break;

    case WebOSPlayer::UNLOADED:
      {
      CancelSourceInfoWait();
      // Only says that the pipeline takes no more calls. The replies to
      // "unload" and "dispose" say when the window may go: WhenUnloaded().
      flutter::EncodableMap result = {
        {flutter::EncodableValue("event"),
         flutter::EncodableValue("onUnloaded")}};
      PushEvent(flutter::EncodableValue(result));
      }
      break;

    default:
      break;
  }
}

// "live", the duration if there is one, and the fields of sourceInfo that the
// platform sent ("webOS NDK API Reference Guide" p. 47). The guide only names
// seekable and trickable.
flutter::EncodableMap VideoPlayer::EncodeStreamInfo(const char* event) {
  flutter::EncodableMap map = {
      {flutter::EncodableValue("event"), flutter::EncodableValue(event)},
      {flutter::EncodableValue("live"),
       flutter::EncodableValue(player_.isLive())}};
  if (!player_.isLive() && player_.getDuration() > 0) {
    map[flutter::EncodableValue("duration")] =
        flutter::EncodableValue(player_.getDuration());
  }
  if (player_.getSeekableInfo()) {
    map[flutter::EncodableValue("seekable")] =
        flutter::EncodableValue(*player_.getSeekableInfo());
  }
  if (player_.getTrickableInfo()) {
    map[flutter::EncodableValue("trickable")] =
        flutter::EncodableValue(*player_.getTrickableInfo());
  }
  return map;
}

// "initialized" is sent once. A later load, or a late sourceInfo, can tell
// something else: a live stream that has ended has a duration.
void VideoPlayer::PushStreamInfo() {
  flutter::EncodableMap info = EncodeStreamInfo("streamInfo");
  if (info != sent_stream_info_) {
    sent_stream_info_ = info;
    PushEvent(flutter::EncodableValue(info));
  }
}

// Without a sourceInfo "initialized" cannot be sent, and Dart would wait for it
// forever.
void VideoPlayer::WaitForSourceInfo() {
  CancelSourceInfoWait();
  source_info_timeout_source_ = player_.attachToGMainLoop([](void* data) -> int {
    VideoPlayer* self = (VideoPlayer*)data;
    self->source_info_timeout_source_ = nullptr;
    self->OnError(ERROR_NO_SOURCE_INFO,
                  "the platform loaded the video but sent no sourceInfo");
    return G_SOURCE_REMOVE;
  }, this, kSourceInfoTimeoutMs);
}

void VideoPlayer::CancelSourceInfoWait() {
  if (source_info_timeout_source_) {
    g_source_destroy(source_info_timeout_source_);
    source_info_timeout_source_ = nullptr;
  }
}

void VideoPlayer::OnInitialized() {
  CancelSourceInfoWait();
  if (player_.isLive()) {
    // A start position, or a seek made before this was known.
    seek_position_ = 0;
    seek_pending_ = false;
  } else {
    // This load may tell a shorter one than the load the seek was made in.
    seek_position_ = LimitToDuration(seek_position_);
  }
  if (buffering_) {
    buffering_ = false;
    PushBufferingEnd();
  }

  if (!is_initialized_) {
    is_initialized_ = true;

    int64_t duration = player_.getDuration();
    int width = player_.getVideoWidth();
    int height = player_.getVideoHeight();
    sent_width_ = width;
    sent_height_ = height;
    bool size_from_tracks = false;
    if (width <= 0 || height <= 0) {
      // No videoInfo yet. Dart never learns another size than this one, so it
      // gets that of the largest rendition. The real one still follows as
      // "videoSize", which places the video plane.
      for (const auto& track : player_.getVideoTracks()) {
        const int w = track.width.value_or(0);
        const int h = track.height.value_or(0);
        if (w > 0 && h > 0 &&
            (!size_from_tracks || int64_t{w} * h > int64_t{width} * height)) {
          width = w;
          height = h;
          size_from_tracks = true;
        }
      }
    }
    LogInfo(TAG) << "OnInitialized(" << texture_id_
        << ",duration:" << duration
        << ",video width:" << width
        << ",height:" << height << ")";

    flutter::EncodableList audio_tracks;
    for (const auto& track : player_.getAudioTracks()) {
      flutter::EncodableMap t = {
        {flutter::EncodableValue("language"), flutter::EncodableValue(track.language)},
        {flutter::EncodableValue("trackId"),  flutter::EncodableValue(track.trackId)},
      };
      audio_tracks.push_back(flutter::EncodableValue(t));
    }

    flutter::EncodableList subtitle_tracks;
    for (const auto& track : player_.getSubtitleTracks()) {
      flutter::EncodableMap t = {
        {flutter::EncodableValue("language"), flutter::EncodableValue(track.language)},
        {flutter::EncodableValue("trackId"),  flutter::EncodableValue(track.trackId)},
      };
      subtitle_tracks.push_back(flutter::EncodableValue(t));
    }

    flutter::EncodableList video_tracks;
    for (const auto& track : player_.getVideoTracks()) {
      video_tracks.push_back(flutter::EncodableValue(EncodeVideoTrack(track)));
    }

    sent_stream_info_ = EncodeStreamInfo("streamInfo");
    flutter::EncodableMap result = {
        {flutter::EncodableValue("duration"),
         flutter::EncodableValue(duration)},
        {flutter::EncodableValue("width"), flutter::EncodableValue(width)},
        {flutter::EncodableValue("height"), flutter::EncodableValue(height)},
        {flutter::EncodableValue("audioTracks"),
         flutter::EncodableValue(audio_tracks)},
        {flutter::EncodableValue("subtitleTracks"),
         flutter::EncodableValue(subtitle_tracks)},
        {flutter::EncodableValue("videoTracks"),
         flutter::EncodableValue(video_tracks)}};
    if (size_from_tracks) {
      result[flutter::EncodableValue("sizeFromTracks")] =
          flutter::EncodableValue(true);
    }
    result.merge(EncodeStreamInfo("initialized"));
    PushEvent(flutter::EncodableValue(result));
    return;
  }
  PushStreamInfo();
  PushVideoSize();
}

void VideoPlayer::OnVideoSizeChanged() {
  if (is_initialized_) {
    PushVideoSize();
  }
}

// "initialized" is sent once, and sourceInfo can come before videoInfo. Sends
// the size so that Dart can place the video plane (webOS-only event).
void VideoPlayer::PushVideoSize() {
  int width = player_.getVideoWidth();
  int height = player_.getVideoHeight();
  if (width > 0 && height > 0 &&
      (width != sent_width_ || height != sent_height_)) {
    sent_width_ = width;
    sent_height_ = height;
    LogInfo(TAG) << "videoSize(" << texture_id_ << "," << width
                 << "x" << height << ")";
    flutter::EncodableMap result = {
        {flutter::EncodableValue("event"),
         flutter::EncodableValue("videoSize")},
        {flutter::EncodableValue("width"), flutter::EncodableValue(width)},
        {flutter::EncodableValue("height"), flutter::EncodableValue(height)}};
    PushEvent(flutter::EncodableValue(result));
  }
}

// Tells Dart which rendition the platform reports as playing (webOS-only
// event). Separate from "videoSize", which only places the video plane.
void VideoPlayer::OnVideoInfoChanged() {
  flutter::EncodableMap result = EncodeVideoTrack(player_.getVideoInfo());
  result[flutter::EncodableValue("event")] = flutter::EncodableValue("videoInfo");
  PushEvent(flutter::EncodableValue(result));
}

void VideoPlayer::OnPlayCompleted() {
  // A live stream has no start to go back to.
  if (looping_ && !player_.isLive()) {
    if (!removed_ && !reload_ && looping_) {
      // GetPosition() reports max(seek_position_, current); clear the old target.
      seek_position_ = 0;
      player_.seek(0,true);
      if (request_play_) {
        Play();
      }
    }
    return;
  }

  LogInfo(TAG) << "OnPlayeCompleted(" << texture_id_ << ")";
  request_play_ = false;
  flutter::EncodableMap result = {{flutter::EncodableValue("event"),
                                   flutter::EncodableValue("completed")}};
  PushEvent(flutter::EncodableValue(result));
}

void VideoPlayer::OnSeekCompleted() {
}

void VideoPlayer::OnBufferingStart() {
  LogInfo(TAG) << "OnBufferingStart(" << texture_id_ << ")";
  buffering_ = true;
  flutter::EncodableMap result = {{flutter::EncodableValue("event"),
                                   flutter::EncodableValue("bufferingStart")}};
  PushEvent(flutter::EncodableValue(result));
}

void VideoPlayer::OnBufferingEnd() {
  LogInfo(TAG) << "OnBufferingEnd(" << texture_id_ << ")";
  buffering_ = false;
  flutter::EncodableMap result = {{flutter::EncodableValue("event"),
                                   flutter::EncodableValue("bufferingEnd")}};
  PushEvent(flutter::EncodableValue(result));

  PushLoaded();
}

// Dart's call has succeeded by now. This tells it what a reload must get.
void VideoPlayer::OnSpeedRefused(double refused, double speed) {
  flutter::EncodableMap result = {
      {flutter::EncodableValue("event"),
       flutter::EncodableValue("speedRefused")},
      {flutter::EncodableValue("refused"), flutter::EncodableValue(refused)},
      {flutter::EncodableValue("speed"), flutter::EncodableValue(speed)}};
  PushEvent(flutter::EncodableValue(result));
}

void VideoPlayer::OnError(int64_t errorCode,const std::string& errorText) {
  if (!retry_network_errors_ || !WebOSPlayer::isNetworkError(errorCode)) {
    ReportError(errorCode, errorText);
    return;
  }
  // Dart decides: it loads again later, or calls GiveUp(). The pipeline goes
  // now, so that it cannot report the same failure twice.
  LogWarn(TAG) << "OnError(" << texture_id_ << "," << errorCode << ","
               << textForLog(errorText) << "): left to Dart";
  network_error_code_ = errorCode;
  network_error_text_ = errorText;
  // seek_position_ is where the last load or seek went.
  const int64_t played = player_.isLive() ? player_.getPlayed()
                                         : GetPosition() - seek_position_;
  if (!buffering_) {
    OnBufferingStart();
  }
  flutter::EncodableMap result = {
      {flutter::EncodableValue("event"), flutter::EncodableValue("networkError")},
      {flutter::EncodableValue("played"), flutter::EncodableValue(played)}};
  PushEvent(flutter::EncodableValue(result));
  Unload();
}

int64_t VideoPlayer::OnRecover() {
  KeepPosition();
  if (!buffering_) {
    SetNetworkBuffering();
  }
  return seek_position_;
}

void VideoPlayer::GiveUp() {
  if (network_error_code_ == 0) {
    return;
  }
  buffering_ = true;  // As Dart sees it since OnError().
  ReportError(network_error_code_, std::string(network_error_text_));
}

void VideoPlayer::ReportError(int64_t errorCode, const std::string& errorText) {
  LogError(TAG) << "OnError(" << texture_id_
      << "," << errorCode
      << "," << textForLog(errorText) << ")";

  if (buffering_) {
    buffering_ = false;
    flutter::EncodableMap result = {{flutter::EncodableValue("event"),
                                     flutter::EncodableValue("bufferingEnd")}};
    PushEvent(flutter::EncodableValue(result));
  }

  if (event_sink_ == nullptr) {
    // No listener yet: FlushPendingEvents() calls this again once Dart
    // listens. Until then the player must stay, or the error is lost.
    pending_error_code_ = errorCode;
    pending_error_text_ = errorText;
    Unload();
    return;
  }
  pending_error_code_ = 0;
  pending_error_text_.clear();

  // Emit before disposing: Dispose() drops the event sink. Upstream disposed
  // first, so no error ever reached Dart. No synthetic "initialized" is
  // sent: it would complete VideoPlayerController.initialize() successfully
  // before the error arrived; the error alone fails it.
  flutter::EncodableMap result = {
      {flutter::EncodableValue("event"), flutter::EncodableValue("onError")}
  };
  event_sink_->Success(flutter::EncodableValue(result));

  // errText pass to _controller.value.errorDescription for a application
  std::string errCode = std::to_string(errorCode);
  std::string errText = errCode + " " + errorText;
  event_sink_->Error(errCode, errText, flutter::EncodableValue(errText));

  // Unloads the pipeline now, in this platform-thread task. Dart asks when it
  // may destroy the window (issue #4) with "unload", which waits.
  plugin_->OnVideoPlayerError(texture_id_);
}

// Tells Dart which media server pipeline this player owns. Sent on every
// (re)load, because a reload creates a new pipeline with a new id.
void VideoPlayer::PushMediaId() {
  std::string media_id = player_.getMediaId();
  if (media_id.empty()) {
    // Mute through the media server needs this id; the log line is how a
    // device run tells whether NDL events carry it at all.
    LogWarn(TAG) << "PushMediaId(" << texture_id_
                 << "): load completed but no mediaId seen;"
                 << " mute cannot work for this pipeline";
    return;
  }
  flutter::EncodableMap result = {
      {flutter::EncodableValue("event"), flutter::EncodableValue("mediaId")},
      {flutter::EncodableValue("mediaId"), flutter::EncodableValue(media_id)}};
  PushEvent(flutter::EncodableValue(result));
}

void VideoPlayer::PushLoaded() {
  if (load_timeout_source_) {
    g_source_destroy(load_timeout_source_);
  }

  load_timeout_source_ = player_.attachToGMainLoop([](void* data) -> int {
    VideoPlayer* self = (VideoPlayer*)data;
    self->load_timeout_source_ = nullptr;
    // The first load can get here from sourceInfo, which the platform sends
    // before loadCompleted. Dart may select a track on "onLoaded", so wait:
    // LOADED sends it again.
    if (!self->removed_ && !self->reload_ &&
        self->player_.getState() != WebOSPlayer::IN_LOADING) {
      flutter::EncodableMap result = {
        {flutter::EncodableValue("event"),
         flutter::EncodableValue("onLoaded")}};
      self->PushEvent(flutter::EncodableValue(result));
    }
    return G_SOURCE_REMOVE;
  }, this, 50);
}

void VideoPlayer::PushBufferingEnd() {
  if (buffering_timeout_source_) {
    g_source_destroy(buffering_timeout_source_);
  }

  buffering_timeout_source_ = player_.attachToGMainLoop([](void* data) -> int {
    VideoPlayer* self = (VideoPlayer*)data;
    self->buffering_timeout_source_ = nullptr;
    if (!self->buffering_) {
      self->OnBufferingEnd();
    }
    return G_SOURCE_REMOVE;
  }, this, 10);
}

void VideoPlayer::PushEvent(const flutter::EncodableValue& value) {
  if (event_sink_) {
    event_sink_->Success(value);
  } else {
    pending_events_.push_back(value);
  }
}

void VideoPlayer::FlushPendingEvents() {
  if (event_sink_) {
    for (auto& value : pending_events_) {
      event_sink_->Success(value);
    }
    pending_events_.clear();

    if (pending_error_code_) {
      ReportError(pending_error_code_, std::string(pending_error_text_));
    }
  }
}

bool VideoPlayer::SetDrm(const std::string &app_id, int drm_type,
                         const std::string &license_server_url)
{
  if (drm_type == 0) return false;

  drm_manager_ = std::make_unique<DrmManager>(
      app_id, license_server_url, drm_type,
      plugin_->PluginRegistrar()->messenger(), &player_, texture_id_,
      [this](const std::string& text) { OnError(ERROR_LICENSE, text); });
  return true;
}
