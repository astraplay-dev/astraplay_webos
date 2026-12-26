// SPDX-FileCopyrightText: Copyright 2023 LG Electronics Inc.
// SPDX-License-Identifier: BSD-3-Clause

#ifndef WEBOS_PLAYER_
#define WEBOS_PLAYER_

#include <atomic>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <optional>
#include <variant>
#include <vector>
#include <string>
#include <glib.h>

class PluginPlayerDelegate;

class WebOSPlayer {
public:
  static const int UNLOADED = 0;
  static const int IN_LOADING = 1;
  static const int LOADED = 2;
  static const int PLAYING = 3;
  static const int PAUSED = 4;
  static const int EOS = 5;
  static const int REMOVED = 6;

  static constexpr int kMaxSlots = 5;

  // How long to wait for "unloadCompleted" once NDL_MediaUnload() has
  // returned. Chosen by this plugin: LG documents no limit.
  static constexpr int64_t kUnloadTimeoutMs = 3000;

  // After error 61440 a load is tried again this often in a row: at once, then
  // after kRecoverDelayMs, doubled each time. The count starts over once a load
  // has played for kGoodPlayMs. LG documents none of this: our numbers.
  static constexpr int kMaxRecoveries = 3;
  static constexpr int64_t kRecoverDelayMs = 2000;
  // An error 701 this long after a change of the speed is about a later one, if
  // there is one.
  static constexpr int64_t kSpeedConfirmMs = 3000;
  static constexpr int64_t kGoodPlayMs = 10000;

  typedef struct {
    std::string language;
    int trackId;
  } AudioTrackInfoCb;

  typedef struct {
    std::string language;
    int trackId;
  } SubtitleTrackInfoCb;

  // One video rendition: a sourceInfo videoTrackInfo[] entry, or the body of
  // a videoInfo event (which has no codec). Field names and types are from
  // "webOS NDK API Reference Guide" p. 48. A field the platform did not send
  // stays empty.
  struct VideoTrackInfoCb {
    std::optional<int> width;
    std::optional<int> height;
    std::optional<int64_t> bitrate;
    std::optional<double> frame_rate;
    std::optional<std::string> codec;

    bool operator==(const VideoTrackInfoCb& other) const {
      return width == other.width && height == other.height &&
             bitrate == other.bitrate && frame_rate == other.frame_rate &&
             codec == other.codec;
    }
  };

  // Public so drm_manager (and other future DRM helpers) can carry a
  // platform-neutral challenge payload across plugin boundaries without
  // depending on the underlying platform's DRM encrypted info struct.
  typedef struct {
    std::string systemId;
    std::string service;
    std::string key;
    std::string sessionId;
    std::string drmMsgType;
    std::string drmData;
    int32_t requestId;
  } DrmEncryptedCb;

  WebOSPlayer(PluginPlayerDelegate* delegate, const std::string& window_id);
  ~WebOSPlayer();

  // Waits, in state IN_LOADING, while an unload is running or every slot is
  // taken. A load that fails after such a wait ends in OnLoadFailed().
  // hint : MPEG-DASH, HLS, SW-AUDIO
  bool load(const std::string& appId,
          const std::string& winId,
          const std::string& uri,
          const std::string& licenseUrl = "",
          const std::string& drmType = "",
          bool use_license_callback = false,
          const std::string& hint = "",
          int64_t start_position = 0,
          int max_width = 0,
          int max_height = 0);
  // Reports UNLOADED right away: no call reaches the pipeline any more. The
  // decoder may still use the window until isUnloading() is false.
  bool unload(bool reset = false);
  bool isUnloading() const { return unloading_; }
  // Blocks until isUnloading() is false. Only for engine shutdown, when the
  // main loop no longer runs.
  void waitForUnload();
  bool play();
  bool pause();
  bool seek(int64_t position, bool update_position = false);
  bool setVolume(int32_t volume);
  // False when the platform refused the speed; the one before then stays. It can
  // also refuse later: OnSpeedRefused(). While no pipeline is loaded this only
  // keeps the speed for when one is.
  bool setPlayRate(double playRate, bool audioOut);
  bool selectTrack(const std::string& type, int64_t trackIndex);
  // These return an empty string on success, else why it failed. Values:
  // "webOS NDK API Reference Guide" p. 37-41.
  std::string setSubtitleEnable(bool enable);
  std::string setSubtitleSync(int64_t offset);
  std::string setSubtitleColor(const std::string& color);
  std::string setSubtitleFontSize(int size);
  std::string setSubtitlePosition(int position);
  std::string setSubtitleEncoding(const std::string& encoding);
  std::string setSubtitleSource(const std::string& url,
                                const std::string& preferred_encodings);
  bool notifyVisibility(bool visibility);

  bool setDrmOperation(const std::string& systemId,
    const std::string& drmData,
    const std::string& drmMsgType,
    const std::string& service,
    const std::string& sessionId,
    int32_t requestId,
    const std::string& kid = "");

  // Whether loading again can help: a network or HLS server error.
  static bool isNetworkError(int64_t code);

  int getState() { return state_; }
  int64_t getCurrentPosition() { return current_; }
  int64_t getDuration() { return duration_; }
  bool isSeekable() { return seekable_; }
  // Whether the stream was still without a duration once it had loaded, see
  // execSourceInfo(). Kept over a reload: it is the same stream.
  bool isLive() { return live_; }
  // What the last sourceInfo said; empty if the platform left it out.
  std::optional<bool> getSeekableInfo() { return seekable_info_; }
  std::optional<bool> getTrickableInfo() { return trickable_info_; }
  // How far the time has moved since the first one of this load or seek. For
  // live streams, whose time need not start at 0.
  int64_t getPlayed();
  bool hasVideo() { return has_video_; }
  bool hasAudio() { return has_audio_; }
  int getVideoWidth() { return videoW_; }
  int getVideoHeight() { return videoH_; }
  const std::vector<AudioTrackInfoCb>& getAudioTracks() { return audio_tracks_; }
  const std::vector<SubtitleTrackInfoCb>& getSubtitleTracks() { return subtitle_tracks_; }
  const std::vector<VideoTrackInfoCb>& getVideoTracks() { return video_tracks_; }
  // What the last videoInfo event reported.
  const VideoTrackInfoCb& getVideoInfo() { return video_info_; }
  std::string stateToString(int state);

  // The media server's id for the current pipeline, from the mediaId every
  // platform event carries. Empty until the first event; changes on reload.
  std::string getMediaId();

  // Names the current pipeline, so that a late answer to one of its events is
  // not given to a later one.
  uint64_t pipeline() const { return pipeline_; }
  bool isCurrent(uint64_t pipeline) const {
    return pipeline_live_ && pipeline_ == pipeline;
  }

  typedef int (*GMainLoopCallback)(void*);
  static GSource* attachToGMainLoop(GMainLoopCallback cb, void* data, int64_t delayed = 0);

private:
  enum MediaPipelineStatus {
    SMP_PLAYING_ERROR = 100,
    SMP_COMMAND_NOT_SUPPORTED = 101,
    SMP_NEED_TO_RELOAD_A_PIPELINE = 102,
    SMP_TAKE_SNAPSHOT_ERROR = 103,
    SMP_FAILED_TO_LOAD = 104,
    SMP_AUDIO_CODEC_NOT_SUPPORTED = 200,
    SMP_VIDEO_CODEC_NOT_SUPPORTED = 201,
    SMP_MEDIA_NOT_FOUND = 202,
    SMP_AV_TYPE_NOT_FOUNDED = 203,
    SMP_FAILED_TO_DEMULTIPLEX = 204,
    SMP_UNKNOWN_SUBTITLE = 210,
    SMP_NETWORK_ERROR = 300,
    SMP_UNSECURED_WIFI = 301,
    SMP_HLS_SERVER_ERROR_302 = 400,
    SMP_HLS_SERVER_ERROR_404 = 401,
    SMP_HLS_SERVER_ERROR_503 = 402,
    SMP_HLS_SERVER_ERROR_504 = 403,
    SMP_DRM_RELATED_ERROR = 500,
    SMP_DRM_INVALID_DRM_TYPE_ERROR = 506,
    SMP_RM_RELATED_ERROR = 600,
    SMP_RESOURCE_ALLOCATION_ERROR = 601,
    SMP_DVR_RESOURCE_ALLOCATION_ERROR = 602,
    SMP_SEEK_FAILURE = 700,
    SMP_SETPLAYRATE_FAILURE = 701,
    SMP_PIPELINE_DIED_ABNORMALLY = 1000,
    SMP_STREAMING_PROTOCOL_RELATED_ERROR = 40000,
    SMP_MEDIA_API_PLAYING_ERROR = 61440,
    SMP_BUFFER_FULL = 61441,
    SMP_BUFFER_LOW = 61442,
    SMP_RESOURCE_ACQUIRE_ERROR = 61456,
  };

  typedef struct {
    std::string appId;
    std::string winId;
    std::string uri;
    std::string licenseUrl;
    std::string drmType;
    bool use_license_callback;
    std::string hint;
    int64_t start_position;
    int max_width;
    int max_height;
  } LoadParams;

  enum BasicCbType {
    kTypeLoadCompleted,
    kTypePlaying,
    kTypePaused,
    kTypeSeekDone,
    kTypeBufferingStart,
    kTypeBufferingEnd,
    kTypeEndOfStream
  };

  typedef struct {
    enum BasicCbType type;
  } BasicCb;

  typedef struct {
    int64_t code;
    std::string text;
  } ErrorCb;

  typedef struct {
    std::optional<bool> seekable;
    std::optional<bool> trickable;
    int64_t duration;  // 0: the platform told none
    bool has_video;
    bool has_audio;
    std::vector<AudioTrackInfoCb> audio_tracks;
    std::vector<SubtitleTrackInfoCb> subtitle_tracks;
    std::vector<VideoTrackInfoCb> video_tracks;
  } SourceInfoCb;

  struct UnloadCompletedCb {
    std::string media_id;
    int64_t time;  // g_get_monotonic_time() when it arrived
  };

  typedef std::variant<BasicCb,
                       UnloadCompletedCb,
                       ErrorCb,
                       SourceInfoCb,
                       VideoTrackInfoCb,
                       DrmEncryptedCb> CallbackVariant;

  struct QueuedCallback {
    uint64_t pipeline;  // pipeline_ when the event arrived
    CallbackVariant cb;
  };

  enum SlotResult { kSlotReady, kSlotBusy, kSlotFailed };

  // The underlying media API exposes a single callback with no user-data
  // parameter, so we route per-instance events through one static
  // trampoline per slot index, then look up the receiving instance from
  // s_slots_.
  static WebOSPlayer* s_slots_[kMaxSlots];
  static std::mutex s_slots_mutex_;
  static bool s_lib_initialized_;
  // Per-slot platform init is kept alive for the process lifetime so the dtor
  // can skip NDL_MediaQuit; a reused slot just re-subscribes. True once init +
  // NDL_MediaSubscribeEvents have been issued for the slot at least once.
  static bool s_slot_initialized_[kMaxSlots];
  // External windowId bound to each slot at its first NDL init. The platform
  // binds the windowId once per slot (init runs once for the process lifetime),
  // so this records it to detect a windowId mismatch when a slot is reused.
  static std::string s_slot_window_id_[kMaxSlots];

  // The last pipelines of each slot, oldest first: their late or repeated
  // "unloadCompleted" must not pass for that of a later one. The number kept
  // is this plugin's own choice. Main loop only.
  struct OldPipeline {
    std::string media_id;
    bool pending;  // its unload was not confirmed
  };
  static constexpr size_t kMaxOldPipelines = 16;
  static std::deque<OldPipeline> s_slot_old_[kMaxSlots];
  // How many earlier pipelines of each slot were given up before their id was
  // known, and until when (g_get_monotonic_time()) their events are expected.
  // The time is this plugin's own choice. Use unknownPipelines(). Main loop
  // only.
  static constexpr int64_t kUnknownMs = 30000;
  static int s_slot_unknown_[kMaxSlots];
  static int64_t s_slot_unknown_until_[kMaxSlots];
  // Players whose load waits for a free slot, oldest first. Main loop only.
  static std::deque<WebOSPlayer*> s_slot_queue_;

  bool allocateSlot();
  void releaseSlot();
  SlotResult acquireSlot();
  void leaveSlotQueue();
  static void wakeSlotQueue();

  std::string ownPayload(const std::string& hint) const;
  std::string appPayload() const;
  bool startLoad();
  void runWaitingLoad();
  bool startUnload();
  void onUnloadCompleted(const UnloadCompletedCb& event);
  void finishUnload(bool confirmed);
  void retirePipeline(bool confirmed);
  // An id that an event brought, and when the last one with it arrived.
  struct SeenId {
    std::string media_id;
    int64_t time;
  };
  void noteId(const std::string& media_id, int64_t time);
  std::vector<SeenId> newIds();
  int unknownPipelines();
  // The entry of old_pipelines_ with this id.
  const OldPipeline* findOld(const std::string& media_id) const;

  static void OnSlotEvent_0(char* event);
  static void OnSlotEvent_1(char* event);
  static void OnSlotEvent_2(char* event);
  static void OnSlotEvent_3(char* event);
  static void OnSlotEvent_4(char* event);

  static void dispatchEvent(int slot, char* event);
  void handleEvent(const std::string& event_json);

  template <typename Call>
  std::string callSubtitle(const char* name, Call call);

  void pushCallback(CallbackVariant cb);
  void popCallbacks();

  void execLoadCompleted();
  void execPlaying();
  void execPaused();
  void execSeekDone();
  void execBufferingStart();
  void execBufferingEnd();
  void execEndOfStream();
  void execError(int64_t code, const std::string& text);
  void execSourceInfo(const SourceInfoCb& info);
  void useSourceInfo(SourceInfoCb info);
  void recover(int64_t code, const std::string& text);
  void cancelRecovery();
  void execVideoInfo(const VideoTrackInfoCb& info);
  void execDrmEncrypted(const DrmEncryptedCb& info);

  PluginPlayerDelegate* delegate_;
  std::string window_id_;
  int slot_;  // Written under s_slots_mutex_.
  bool visibility_;
  double speed_;
  // The speed before the last change.
  double previous_speed_ = 1.0;
  // The changes sent to this pipeline that an error 701 can be about, oldest
  // first. LG documents no event for a speed that was taken, so a change is
  // unconfirmed for kSpeedConfirmMs, and the last one until its 701 has come.
  struct SpeedChange {
    gint64 time;
    bool failed;  // The call itself was refused.
  };
  std::vector<SpeedChange> speed_changes_;
  void dropConfirmedSpeeds();
  void onSpeedRefused();
  double volume_;
  bool audio_out_;
  int state_;
  std::atomic<int64_t> current_;
  // The first currentTime of this load or seek; -1 before it.
  std::atomic<int64_t> first_time_{-1};
  int64_t duration_;
  bool seekable_;
  std::optional<bool> seekable_info_;
  std::optional<bool> trickable_info_;
  bool live_ = false;
  // Whether a sourceInfo was used, so that OnInitialized() may be called.
  bool source_known_ = false;
  // One without a duration, while the pipeline is loading.
  std::optional<SourceInfoCb> waiting_source_;
  bool has_video_;
  bool has_audio_;
  int videoW_;
  int videoH_;
  std::vector<AudioTrackInfoCb> audio_tracks_;
  std::vector<SubtitleTrackInfoCb> subtitle_tracks_;
  std::vector<VideoTrackInfoCb> video_tracks_;
  VideoTrackInfoCb video_info_;  // platform thread only
  bool buffering_;
  LoadParams loadParams_;
  std::string media_id_;  // guarded by mutex_
  // Every id an event brought since the load; guarded by mutex_.
  std::vector<SeenId> seen_ids_;
  // s_slot_old_ of this slot when the pipeline was loaded; guarded by mutex_.
  std::deque<OldPipeline> old_pipelines_;
  static GMainContext* s_main_context_;

  // load() was called but NDL_MediaLoadWithOption() was not, see load().
  bool load_waiting_ = false;
  // Whether a load of this stream has completed.
  bool loaded_once_ = false;

  int recoveries_ = 0;  // see kMaxRecoveries
  // Runs while a load after an error waits for its time.
  GSource* recover_source_ = nullptr;

  // Whether the current pipeline is over although it was not unloaded: the
  // system took it, and its "unloadCompleted" has come. Main loop only.
  bool pipeline_over_ = false;

  bool unloading_ = false;
  // New ids whose "unloadCompleted" came during this unload. Main loop only.
  std::vector<std::string> confirmed_ids_;
  int64_t unload_deadline_ = 0;  // g_get_monotonic_time()

  std::vector<QueuedCallback> callbacks_;  // guarded by mutex_
  std::recursive_mutex mutex_;
  std::condition_variable_any unload_event_;  // with mutex_
  // Both guarded by mutex_, and written on the platform thread. Events are
  // dropped while no pipeline is live, and when a later one took its place.
  bool pipeline_live_ = false;
  uint64_t pipeline_ = 0;
  GSource* idle_source_ = nullptr;
  GSource* timer_source_ = nullptr;
  GSource* unload_source_ = nullptr;
  GSource* slot_source_ = nullptr;
};
#endif  // WEBOS_PLAYER_
