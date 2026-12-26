static void subtitles() {
  auto style = [](int64_t id, const char* c, int64_t s, int64_t p,
                  const char* e) {
    SubtitleStyleMessage m(id);
    if (c) m.set_color(std::string_view(c));
    if (s != 99) m.set_font_size(s);
    if (p != 99) m.set_position(p);
    if (e) m.set_encoding(std::string_view(e));
    return m;
  };
  using V = std::vector<std::string>;
  Rig r;
  int64_t a = r.create(), b = r.create();
  ndl.clear();
  std::string early =
      send("setSubtitleStyle", style(b, "red", 99, 99, nullptr));
  SubtitleSourceMessage src(b, "http://a/x.smi");
  std::string early2 = send("setSubtitleSource", src);
  check(
      "while loading: both fail, NDL is not called",
      early ==
              "subtitle_failed: setSubtitleColor: the pipeline is not loaded" &&
          early2 ==
              "subtitle_failed: setSubtitleSource: the pipeline is not "
              "loaded" &&
          ndl.empty());
  emit(0, LOADED);
  emit(1, LOADED);
  ndl.clear();
  std::string e = send("setSubtitleStyle", style(b, "white", 2, -2, "EUCKR"));
  check("all fields, each after selecting slot 1",
        e.empty() && ndl == V{"1:color white", "1:size 2", "1:position -2",
                              "1:encoding EUCKR"});
  ndl.clear();
  e = send("setSubtitleStyle", style(a, nullptr, 0, 99, nullptr));
  check("only the set field, slot 0, size 0",
        e.empty() && ndl == V{"0:size 0"});
  ndl.clear();
  e = send("setSubtitleSource", src);
  check("source without encodings sends an empty string",
        e.empty() && ndl == V{"1:source http://a/x.smi []"});
  src.set_preferred_encodings(std::string_view("EUC-KR,WINDOWS-1252"));
  ndl.clear();
  e = send("setSubtitleSource", src);
  check("source with encodings",
        e.empty() && ndl == V{"1:source http://a/x.smi [EUC-KR,WINDOWS-1252]"});
  refuse = {"color", "position", "source"};
  ndl.clear();
  e = send("setSubtitleStyle", style(b, "red", 1, 1, "UTF-8"));
  check("two refused fields: the rest applied, both reported",
        ndl.size() == 4 && e == "subtitle_failed: setSubtitleColor: ndl says "
                                "no; setSubtitlePosition: ndl says no");
  e = send("setSubtitleSource", src);
  check("refused source",
        e == "subtitle_failed: setSubtitleSource: ndl says no");
  refuse.clear();
  ndl.clear();
  e = send("setSubtitleEnable", SubtitleEnableMessage(b, true)) +
      send("setSubtitleSync", SubtitleSyncMessage(b, -250)) +
      send("selectTrack", TrackMessage(b, "externalText", 0));
  check("enable, sync and externalText, each after selecting slot 1",
        e.empty() &&
            ndl == V{"1:enable 1", "1:sync -250", "1:select externalText0"});
  refuse = {"enable", "sync", "select"};
  check("refused enable",
        send("setSubtitleEnable", SubtitleEnableMessage(b, true)) ==
            "subtitle_failed: setSubtitleEnable: ndl says no");
  check("refused sync", send("setSubtitleSync", SubtitleSyncMessage(b, 1)) ==
                            "subtitle_failed: setSubtitleSync: ndl says no");
  check("refused externalText and text",
        send("selectTrack", TrackMessage(b, "externalText", 0))
                    .find("select_failed: ") == 0 &&
            send("selectTrack", TrackMessage(b, "text", 0))
                    .find("select_failed: ") == 0);
  check("refused audio", send("selectTrack", TrackMessage(b, "audio", 0))
                                 .find("select_failed: ") == 0);
  refuse.clear();
  r.aux("unload", b);
  ndl.clear();
  e = send("setSubtitleStyle", style(b, "red", 99, 99, nullptr));
  check("unloaded: fails, NDL is not called", !e.empty() && ndl.empty());
  e = send("setSubtitleStyle", style(999, "red", 99, 99, nullptr));
  std::string e2 = send("setSubtitleSource", SubtitleSourceMessage(999, "u"));
  check("unknown player",
        e == "Invalid argument: Player not found." && e2 == e);
}
