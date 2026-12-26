// The start position: first load only.
#include "fake_ndl.h"
int main() {
  setenv("FLUTTER_APP_ID", "app", 1);
  auto start = [](CreateMessage& m) { m.set_start_position((int64_t)90000); };
  auto has1 = [](const char* s) {
    return loadOption.find(s) != std::string::npos;
  };
  {
    Rig r;
    int64_t a = r.create(start);
    check("first load starts there",
          has1("\"transmission\":{\"playTime\":{\"start\":90000}}"));
    std::cout << "     " << loadOption << "\n";
    check("and that is the position",
          r.p->Position(TextureMessage(a)).value().position() == 90000);
    emit(0, SRC);
    emit(0, LOADED);
    emit(0, at(95000));
    r.aux("unload", a);
    unloaded(0);
    r.aux("reload", a);
    check("resume goes on at the current position", has1("\"start\":95000"));
  }
  {
    Rig r;
    int64_t a = r.create(start);
    r.aux("unload", a);
    unloaded(0);
    r.aux("reload", a);
    check("hidden before anything played: starts there again",
          has1("\"start\":90000"));
  }
  {
    Rig r;
    int64_t a = r.create(start);
    emit(0, SRC);
    emit(0, LOADED);
    emit(0, at(95000));
    r.p->SeekTo(PositionMessage(a, 1000), [](auto) {});
    r.aux("unload", a);
    unloaded(0);
    r.aux("reload", a);
    check("a seek back wins over it", has1("\"start\":1000"));
  }
  {
    Rig r;
    r.create();
    check("no start position by default", !has1("transmission"));
  }
  return finish();
}
