// The active library view already contains the platform and Favorites filters.
enum { ALPHABET_COLUMNS = 7, ALPHABET_ROWS = 4, ALPHABET_SIZE = 27 };
typedef struct {
  int first[ALPHABET_SIZE], count[ALPHABET_SIZE];
  int selected, open, waitRelease, held;
  uint32_t repeatAt;
} LibraryAlphabet;

static int alphabetBucket(const char *name) {
  // Match compareTargetNames' ASCII casing without changing library order.
  unsigned char c = (unsigned char)name[0];
  if (c >= 'a' && c <= 'z') c -= 'a' - 'A';
  return c >= 'A' && c <= 'Z' ? 1 + c - 'A' : 0;
}

static void alphabetOpen(LibraryAlphabet *picker, TargetList *titles, int selected) {
  *picker = (LibraryAlphabet){.open = 1};
  for (int i = 0; i < titles->total; i++) {
    int bucket = alphabetBucket(getTargetByIdx(titles, i)->name);
    if (!picker->count[bucket]) picker->first[bucket] = i;
    picker->count[bucket]++;
    if (i == selected) picker->selected = bucket;
  }
}

static int alphabetStep(const LibraryAlphabet *picker, int direction, int stride) {
  int start = picker->selected;
  for (int i = 0; i < ALPHABET_SIZE; i++) {
    int next = lunaNavWrap(ALPHABET_SIZE, start + direction * (stride + i));
    if (next != start && picker->count[next]) return next;
  }
  return start;
}

// Center the last six letters. Measure horizontal distances in half cells.
static int alphabetColumn(int index) {
  return 2 * (index % ALPHABET_COLUMNS) + (index / ALPHABET_COLUMNS == ALPHABET_ROWS - 1);
}

static int alphabetVertical(const LibraryAlphabet *picker, int direction) {
  int column = alphabetColumn(picker->selected);
  int row = picker->selected / ALPHABET_COLUMNS;
  for (int i = 1; i < ALPHABET_ROWS; i++) {
    int first = lunaNavWrap(ALPHABET_ROWS, row + direction * i) * ALPHABET_COLUMNS;
    int best = -1, distance = ALPHABET_COLUMNS * 2;
    for (int j = first; j < first + ALPHABET_COLUMNS && j < ALPHABET_SIZE; j++) {
      if (!picker->count[j]) continue;
      int delta = alphabetColumn(j) - column;
      if (delta < 0) delta = -delta;
      // Prefer the same logical column when two centered cells are equidistant.
      if (delta < distance || (delta == distance &&
          j % ALPHABET_COLUMNS == picker->selected % ALPHABET_COLUMNS)) {
        distance = delta;
        best = j;
      }
    }
    if (best >= 0) return best;
  }
  return picker->selected;
}

// Only a confirmed selection returns a library index. Suppress the closing
// press until neutral so Cross cannot launch and Circle cannot switch views.
static int alphabetInput(LibraryAlphabet *picker, int input, int pressed, uint32_t now) {
  if (pressed & (PAD_CIRCLE | PAD_L2 | PAD_CROSS)) {
    picker->open = 0;
    picker->waitRelease = 1;
    return pressed & (PAD_CIRCLE | PAD_L2) ? -1 : picker->first[picker->selected];
  }
  int move = input & (PAD_LEFT | PAD_RIGHT | PAD_UP | PAD_DOWN | PAD_L1 | PAD_R1);
  if (move != picker->held) {
    picker->held = move;
    picker->repeatAt = now + 320;
    if (!(move & pressed)) return -1;
  } else if (!move || (int32_t)(now - picker->repeatAt) < 0) {
    return -1;
  } else picker->repeatAt = now + 105;
  if (move & (PAD_L1 | PAD_R1))
    picker->selected = alphabetStep(picker, move & PAD_L1 ? -1 : 1, 5);
  else if (move & (PAD_UP | PAD_DOWN))
    picker->selected = alphabetVertical(picker, move & PAD_UP ? -1 : 1);
  else
    picker->selected = alphabetStep(picker, move & PAD_LEFT ? -1 : 1, 1);
  return -1;
}

static int alphabetY(int y) {
  return (y * gsGlobal->Height + 240) / 480;
}

// Fade to transparent at the rim so the focus has no visible tile edges.
static void alphabetGlow(int x, int y, int rx, int ry, uint64_t color) {
  const uint64_t clear = color & ~(0xffULL << 24);
  float lastX = x + rx, lastY = y;
  for (int i = 1; i <= 16; i++) {
    const uint32_t phase = (uint32_t)i << 12;
    const float nextX = x + discWave(phase + 0x4000) * rx / 127.0f;
    const float nextY = y + discWave(phase) * ry / 127.0f;
    gsKit_prim_triangle_gouraud(gsGlobal, x, y, lastX, lastY, nextX, nextY,
                                1, color, clear, clear);
    lastX = nextX;
    lastY = nextY;
  }
}

static void drawAlphabetMatch(const char *name, int matches) {
  char count[56];
  snprintf(count, sizeof(count), lunaText(matches == 1 ? "%d game" : "%d games"), matches);
  const float scale = 0.8f;
  const int countWidth = (int)(getLineDrawWidth(count) * scale) + 2;
  const int gap = 24, maxTitle = 396 - gap - countWidth;
  int titleWidth = getQuickMenuTextWidth(name);
  if (titleWidth > maxTitle) titleWidth = maxTitle;
  const int x = (gsGlobal->Width - titleWidth - gap - countWidth) / 2;
  const int y = alphabetY(332), dot = x + titleWidth + gap / 2;
  const uint64_t ice = GS_SETREG_RGBA(138, 211, 255, 128);
  drawQuickMenuTextWindow(x, y-18, x+titleWidth, y+18, 5, ColorSelectedText,
                          ALIGN_LEFT | ALIGN_VCENTER, name);
  gsKit_prim_sprite(gsGlobal, dot-1, y-1, dot+2, y+2, 5, ice);
  drawSmoothTextWindow(x+titleWidth+gap, y-18, gsGlobal->Width-x, y+18,
                       5, scale, ice, ALIGN_LEFT | ALIGN_VCENTER, count);
}

static void drawLibraryAlphabet(const LibraryAlphabet *picker, TargetList *titles) {
  const int center = gsGlobal->Width / 2;
  const uint64_t blend = gsGlobal->PrimAlpha;
  const int alpha = gsGlobal->PrimAlphaEnable, pabe = gsGlobal->PABE;
  const int alphaTest = gsGlobal->Test->ATE;
  gsKit_set_test(gsGlobal, GS_ZTEST_OFF);
  gsKit_set_test(gsGlobal, GS_ATEST_OFF);
  gsGlobal->PrimAlphaEnable = GS_SETTING_ON;
  gsKit_set_primalpha(gsGlobal, GS_SETREG_ALPHA(0, 1, 0, 1, 0), 0);

  // Leave a trace of the library around the edges, quieting artwork under the letters.
  gsKit_prim_sprite(gsGlobal, 0, 0, gsGlobal->Width, gsGlobal->Height, 0,
                    GS_SETREG_RGBA(0, 0, 0, 116));
  alphabetGlow(center, alphabetY(215), 410, alphabetY(286), GS_SETREG_RGBA(0, 0, 0, 108));

  const int selected = picker->selected;
  for (int i = 0; i < ALPHABET_SIZE; i++) {
    const int x = center + (alphabetColumn(i) - 6) * 25;
    const int y = alphabetY(147 + i / ALPHABET_COLUMNS * 44);
    const int focus = selected == i;
    if (focus) {
      const int line = y + alphabetY(17);
      // Drawing the preceding glyphs re-enables the font alpha test.
      gsKit_set_test(gsGlobal, GS_ATEST_OFF);
      alphabetGlow(x, y, 37, alphabetY(32), GS_SETREG_RGBA(30, 135, 255, 36));
      alphabetGlow(x, y, 20, alphabetY(19), GS_SETREG_RGBA(80, 183, 255, 48));
      alphabetGlow(x, line, 25, 6, GS_SETREG_RGBA(64, 180, 255, 56));
      alphabetGlow(x, line, 19, 3, GS_SETREG_RGBA(120, 222, 255, 128));
      alphabetGlow(x, line, 12, 2, GS_SETREG_RGBA(255, 255, 255, 128));
    }
    char letter[] = {"#ABCDEFGHIJKLMNOPQRSTUVWXYZ"[i], 0};
    const float scale = focus ? 1.3f : 1.0f;
    const uint64_t ink = focus ? GS_SETREG_RGBA(255, 255, 255, 128) :
        picker->count[i] ? GS_SETREG_RGBA(219, 230, 243, 128) : GS_SETREG_RGBA(80, 96, 118, 112);
    drawSmoothTextWindow(x-25, y-18, x+25, y+18, 5, scale, ink, ALIGN_CENTER, letter);
  }

  const ButtonPrompt header = {ICON_L2, "A - Z"};
  drawPromptBar(center-85, alphabetY(76), center+85, alphabetY(116), 6, ColorGrey,
                (PromptBar){NULL,&header,1});
  Target *first = getTargetByIdx(titles, picker->first[selected]);
  drawAlphabetMatch(first->name, picker->count[selected]);
  const ButtonPrompt actions[] = {{ICON_CROSS,lunaText("Jump")}, {ICON_CIRCLE,lunaText("Cancel")}};
  drawPromptBar(center-150, alphabetY(360), center+150, alphabetY(400), 6, FooterTextColor,
                (PromptBar){NULL,actions,2});
  gsGlobal->PrimAlphaEnable = alpha;
  gsKit_set_primalpha(gsGlobal, blend, pabe);
  gsKit_set_test(gsGlobal, alphaTest ? GS_ATEST_ON : GS_ATEST_OFF);
  gsKit_set_test(gsGlobal, GS_ZTEST_ON);
}
