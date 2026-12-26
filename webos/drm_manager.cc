#include "drm_manager.h"
#include <glib.h>

#ifdef TAG
#undef TAG
#endif
#define TAG "DrmManager::"

DrmManager::DrmManager(const std::string &app_id, const std::string &licenseUrl,
                       int drm_type, flutter::BinaryMessenger* messenger,
                       WebOSPlayer* player_instance, int64_t texture_id,
                       std::function<void(const std::string&)> on_failure)
    : app_id_(app_id),
      licenseUrl_(licenseUrl),
      str_drmType_(drmTypeToString(drm_type)),
      webos_player_instance_(player_instance),
      texture_id_(texture_id),
      on_failure_(std::move(on_failure)) {
        drm_method_channel_ = std::make_unique<flutter::MethodChannel<flutter::EncodableValue>>(
          messenger,
          "dev.flutter.video_player_drm.drm",
          &flutter::StandardMethodCodec::GetInstance());
}

DrmManager::~DrmManager() {
  alive_->store(false);  // stop any pending license callback from using us
}

std::string DrmManager::getLicenseUrl() {
  return licenseUrl_;
}

std::string DrmManager::getDrmType() {
  return str_drmType_;
}

std::string DrmManager::drmTypeToString(const int &drmType) {
  switch (drmType)
  {
  case 1:
    return "PLAYREADY";
  case 2:
    return "WIDEVINE";
  default:
    return "none";
  }
}

void DrmManager::processChallenge(const WebOSPlayer::DrmEncryptedCb& info) {
  if (!drm_method_channel_) return;

  // Base64 decode the challenge body the platform DRM client handed us so
  // the Flutter side receives raw bytes ready for the license server.
  std::vector<uint8_t> actual_challenge;
  gsize decoded_length = 0;
  guchar* decoded_data = g_base64_decode(info.drmData.c_str(), &decoded_length);
  if (!decoded_data || decoded_length == 0) {
    LogError(TAG) << "Failed to decode challenge data for session " << info.sessionId;
    actual_challenge.assign(info.drmData.begin(), info.drmData.end());
  } else {
    actual_challenge.assign(decoded_data, decoded_data + decoded_length);
  }
  g_free(decoded_data);

  flutter::EncodableMap args;
  args[flutter::EncodableValue("challenge")] = flutter::EncodableValue(actual_challenge);
  args[flutter::EncodableValue("sessionId")] = flutter::EncodableValue(info.sessionId);
  // Which player asks: Dart has one licence callback for each.
  args[flutter::EncodableValue("textureId")] = flutter::EncodableValue(texture_id_);

  // Capture the DRM challenge fields we'll need to relay the license back to
  // the platform DRM client. Capture by value because the original info
  // object goes out of scope before the async license-server reply lands.
  const std::string systemId   = info.systemId;
  const std::string service    = info.service;
  const std::string key        = info.key;
  const std::string sessionId  = info.sessionId;
  const int32_t     requestId  = info.requestId;

  // Capture by value (not `this`): the reply may arrive after dispose, or when
  // the pipeline that asked is gone, and then it is of no use to anyone.
  WebOSPlayer* player = webos_player_instance_;
  const uint64_t pipeline = player->pipeline();
  auto wanted = [player, pipeline, alive = alive_]() {
    return alive->load() && player->isCurrent(pipeline);
  };
  // Without a licence the platform would wait and the app never know. A copy
  // of the function: the call may end in this object's own destruction.
  auto fail = [wanted, sessionId,
               on_failure = on_failure_](const std::string& text) {
    if (wanted()) {
      LogError(TAG) << "no licence for session " << sessionId;
      on_failure(text);
    }
  };
  auto result_handler = std::make_unique<flutter::MethodResultFunctions<flutter::EncodableValue>>(
      [=](const flutter::EncodableValue* value) {
        const auto* bytes =
            value ? std::get_if<std::vector<uint8_t>>(value) : nullptr;
        if (!bytes || bytes->empty()) {
          fail("the licence callback returned no licence");
          return;
        }
        if (!wanted()) return;
        LogInfo(TAG) << "license response: " << bytes->size() << " bytes";
        if (!player->setDrmOperation(systemId,
                                     std::string(bytes->begin(), bytes->end()),
                                     "update", service, sessionId, requestId,
                                     key)) {
          fail("the platform refused the licence");
        }
      },
      [fail](const std::string&, const std::string& message,
             const flutter::EncodableValue*) {
        fail("the licence callback failed: " + message);
      },
      [fail]() { fail("nothing answered the licence request"); });

  drm_method_channel_->InvokeMethod(
      "requestDrmLicense",
      std::make_unique<flutter::EncodableValue>(args),
      std::move(result_handler)
  );
}