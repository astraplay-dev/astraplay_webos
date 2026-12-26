// Declares only the NDL calls that the plugin uses, so that it compiles without
// LG's SDK. Written for these tests; LG's own header is not part of this
// repository. fake_ndl.h defines the calls.
#pragma once

extern "C" {
const char* NDL_MediaGetError();
int NDL_MediaSetPlayer(int player);
int NDL_MediaInitWithWindowId(int reserved, const char* window_id);
int NDL_MediaSubscribeEvents(void (*callback)(char* event));
int NDL_MediaUnsubscribeEvents();
int NDL_MediaLoadWithOption(const char* uri, const char* option);
int NDL_MediaUnload();
int NDL_MediaPlay();
int NDL_MediaPause();
int NDL_MediaSeekTo(long long position);
int NDL_MediaSetPlaybackRate(double rate);
int NDL_MediaSelectTrack(const char* type, int index);
int NDL_MediaSetSubtitleEnable(bool enable);
int NDL_MediaSetSubtitleSync(int offset);
int NDL_MediaSetSubtitleColor(const char* color);
int NDL_MediaSetSubtitleFontSize(int size);
int NDL_MediaSetSubtitlePosition(int position);
int NDL_MediaSetSubtitleEncoding(const char* encoding);
int NDL_MediaSetSubtitleSource(const char* url, const char* encodings);
int NDL_MediaSetDrmOperation(const char* system_id, const char* data,
                             const char* message_type, const char* service,
                             const char* key, const char* session_id,
                             int request_id);
}
