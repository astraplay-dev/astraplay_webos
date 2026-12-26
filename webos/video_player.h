// SPDX-FileCopyrightText: Copyright 2023 LG Electronics Inc.
// SPDX-License-Identifier: BSD-3-Clause

#ifndef VIDEO_PLAYER_H_
#define VIDEO_PLAYER_H_

#include <flutter/encodable_value.h>
#include <flutter/event_channel.h>
#include <flutter/plugin_registrar.h>
#include "plugin_player_delegate.h"
#include "webos_player.h"
#include "drm_manager.h"

#include <functional>
#include <memory>
#include <mutex>
#include <queue>
#include <string>

class DrmManager;
class VideoPlayerPlugin;

class VideoPlayer : public PluginPlayerDelegate {
public:
  static const int64_t ERROR_PLUGIN = -1;
  static const int64_t ERROR_WINID = -2;
  static const int64_t ERROR_LOAD = -3;
  static const int64_t ERROR_NO_SOURCE_INFO = -4;
  static const int64_t ERROR_LICENSE = -5;
  // How long after "loadCompleted" a player that knows nothing about its
  // stream fails. Our number: LG says that "sourceInfo" comes before it.
  static constexpr int64_t kSourceInfoTimeoutMs = 5000;
  using ErrorCallback = std::function<void(int64_t)>;

  VideoPlayer(VideoPlayerPlugin* plugin,
        const bool visibility,
        const std::string& window_id,
        const std::string& uri,
        int drm_type,
        const std::string &license_server_url,
        bool use_license_callback,
        const std::string& hint,
        int max_width = 0,
        int max_height = 0,
        int64_t start_position = 0,
        bool retry_network_errors = false);
  virtual ~VideoPlayer();

  int64_t GetTextureId() { return texture_id_; }
  void Unload();
  // False when the pipeline did not load. The error was then sent to Dart and
  // the player disposed: touch it no more.
  bool Reload(const std::string& window_id);

  // Reports the network error that the last "networkError" event was about.
  // That disposes the player.
  void GiveUp();

  void Play();
  void Pause();
  void SetLooping(bool is_looping);
  void SetVolume(double volume);
  // False when the platform refused it.
  bool SetPlaybackSpeed(double speed);
  void Seek(int64_t position);
  int64_t GetPosition();
  // False when the platform refused the track or the pipeline is not loaded.
  bool SelectTrack(const std::string& type, int64_t index);
  // These return an empty string on success, else why it failed.
  std::string SetSubtitleEnable(bool enable);
  std::string SetSubtitleSync(int64_t offset);
  std::string SetSubtitleColor(const std::string& color);
  std::string SetSubtitleFontSize(int64_t size);
  std::string SetSubtitlePosition(int64_t position);
  std::string SetSubtitleEncoding(const std::string& encoding);
  std::string SetSubtitleSource(const std::string& url,
                                const std::string& preferred_encodings);
  void Dispose();
  // Runs [done] once, when the window may be destroyed: at once if no unload
  // is running, else when it is over. Call it after Unload() or Dispose().
  void WhenUnloaded(std::function<void()> done);
  // Blocks until then. Only for engine shutdown.
  void WaitForUnload() { player_.waitForUnload(); }

  void SetVisibility(bool visibility);
  bool IsPlaying() { return request_play_; }
  // Whether the system took the pipeline while it played, and nothing has
  // loaded or paused it since.
  bool IsRemovedAtPlaying() { return removed_ && removed_at_playing_; }
  // Such a player will not go on by itself: tells Dart that it is paused.
  void StayRemoved();
  void OnPlayingStateChanged(bool playing);
  DrmManager* GetDrmManager() { return drm_manager_.get(); }
  WebOSPlayer* GetWebOSPlayer() { return &player_; }

// Call at WebOSPlayer.
  virtual void OnStateChanged(int state) override;
  virtual void OnUnloadCompleted() override;
  virtual void OnLoadFailed() override;
  virtual void OnInitialized() override;
  virtual void OnVideoInfoChanged() override;
  virtual void OnVideoSizeChanged() override;
  virtual void OnPlayCompleted() override;
  virtual void OnSeekCompleted() override;
  virtual void OnBufferingStart() override;
  virtual void OnBufferingEnd() override;
  virtual void OnSpeedRefused(double refused, double speed) override;
  virtual void OnError(int64_t errCode,const std::string& errText) override;
  virtual int64_t OnRecover() override;

private:
  void ReportError(int64_t errorCode, const std::string& errorText);
  void SetUpEventChannel(flutter::BinaryMessenger *messenger);
  bool IsValidWindowId();
  bool LoadPipeline(int64_t start_position);
  void KeepPosition();
  void SetNetworkBuffering();
  void PushLoaded();
  void PushStreamInfo();
  void PushVideoSize();
  int64_t LimitToDuration(int64_t position);
  void WaitForSourceInfo();
  void CancelSourceInfoWait();
  flutter::EncodableMap EncodeStreamInfo(const char* event);
  void PushMediaId();
  void PushBufferingEnd();
  void PushEvent(const flutter::EncodableValue& value);
  void FlushPendingEvents();
  bool SetDrm(const std::string &app_id, int drm_type,
              const std::string &license_server_url);

  VideoPlayerPlugin* plugin_ = nullptr;
  int64_t texture_id_;
  std::string window_id_;
  std::string app_id_;
  std::string uri_;
  int drm_type_;
  std::string license_server_url_;
  bool use_license_callback_ ;
  std::string hint_;
  int max_width_;   // 0: no limit set
  int max_height_;

  bool request_play_ = false;
  bool looping_ = false;
  bool removed_ = false;
  bool removed_at_playing_ = false;
  bool reload_ = false;
  bool buffering_ = false;
  // Whether Dart loads again after a network error, see OnError().
  bool retry_network_errors_ = false;
  int64_t network_error_code_ = 0;
  std::string network_error_text_;
  int64_t pending_error_code_ = 0;
  std::string pending_error_text_;
  WebOSPlayer player_;

  bool is_initialized_ = false;
  // The videoInfo size last sent to Dart, in "initialized" or "videoSize".
  int sent_width_ = 0;
  int sent_height_ = 0;
  // What "initialized" or "streamInfo" last told Dart about the stream.
  flutter::EncodableMap sent_stream_info_;
  int64_t seek_position_ = 0;
  // A seek to seek_position_ that must wait for the pipeline to load.
  bool seek_pending_ = false;
  std::unique_ptr<flutter::EventChannel<flutter::EncodableValue>>
      event_channel_;
  std::unique_ptr<flutter::EventSink<flutter::EncodableValue>> event_sink_;
  std::unique_ptr<DrmManager> drm_manager_;

  bool disposed_ = false;
  std::vector<std::function<void()>> unloaded_cbs_;
  GSource* buffering_timeout_source_ = nullptr;
  GSource* load_timeout_source_ = nullptr;
  GSource* source_info_timeout_source_ = nullptr;
  std::vector<flutter::EncodableValue> pending_events_;
};
#endif  // FLUTTER_PLUGIN_VIDEO_PLAYER_H_
