// talk_test.cpp — what the CARD reads, word by word (talk_test.sh compares it to talk_text.py, MESURES §411):
// one line per text given, its tokens as bank indices, "+" before a joined word, "_" for a pause.
#include <stdio.h>
#include "TalkModule.h"
int main(int argc, char** argv) {
  static TalkModule::State s;
  for (int a = 1; a < argc; a++) {
    TalkModule::read(&s, argv[a]);
    for (int i = 0; i < s.ntok; i++) {
      const int t = s.tok[i];
      if (t == TalkModule::PAUSE) printf("_ ");
      else printf("%s%d ", (t & TalkModule::JOINED) ? "+" : "", t & ~TalkModule::JOINED);
    }
    printf("\n");
  }
}
