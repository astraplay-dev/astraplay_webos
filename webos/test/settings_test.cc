// B2's checks of track selection and subtitles.
#include "fake_ndl.h"
#include "subtitle_test.h"
int main() {
  setenv("FLUTTER_APP_ID", "app", 1);
  subtitles();
  return finish();
}
