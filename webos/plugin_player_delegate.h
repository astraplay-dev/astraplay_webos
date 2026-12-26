#ifndef PLUGIN_PLAYER_DELEGATE_H_
#define PLUGIN_PLAYER_DELEGATE_H_

class PluginPlayerDelegate {
public:
// Call at WebOSPlayer
  virtual void OnStateChanged(int state) = 0;
  // After OnStateChanged(UNLOADED): the platform has let go of the window, or
  // did not answer in time. Not called when there was nothing to wait for.
  virtual void OnUnloadCompleted() = 0;
  // A load that had to wait failed. load() itself reports the others.
  virtual void OnLoadFailed() = 0;
  virtual void OnInitialized() = 0;
  virtual void OnVideoInfoChanged() = 0;
  // After OnInitialized(), when getVideoWidth() or getVideoHeight() changed.
  virtual void OnVideoSizeChanged() = 0;
  virtual void OnPlayCompleted() = 0;
  virtual void OnSeekCompleted() = 0;
  virtual void OnBufferingStart() = 0;
  virtual void OnBufferingEnd() = 0;
  // The platform did not take a speed after all; [speed] is the one that counts.
  virtual void OnSpeedRefused(double refused, double speed) = 0;
  virtual void OnError(int64_t errCode,const std::string& errText) = 0;
  // The stream is about to be loaded again after an error. Returns the position
  // to load it at.
  virtual int64_t OnRecover() = 0;
};

#endif //PLUGIN_PLAYER_DELEGATE_H_

