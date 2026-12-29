#include "dessen.h"

#define REC (DSN_SHELF_RECORD_MAX + 1)
#define FIELD_MAX 255
#define SKIP_MAX 16
#define COVER_CAP 10240
#define TILES 6

enum { F_SWITCH, F_RESUME, F_TILE };

typedef struct {
  int x, y, w, h;
} Rect;

typedef struct {
  char buf[REC];
  const char *path, *title, *author;
  int index, pct;
} Book;

static const char *const tile_label[TILES] = {"Library", "Discover", "Apps", "Insights", "Phone setup", "Settings"};
static const int tile_dest[TILES] = {DSN_HOME_LIBRARY, DSN_HOME_OPDS,     DSN_HOME_PLUGINS,
                                     -1,               DSN_HOME_TRANSFER, DSN_HOME_SETTINGS};
static const char insights_app[] = "/plugins/enve-insights/app.bin";
static const char hints[] = "Exit\nSelect\nUp\nDown";

static Book shelf[2];
static Book *cur = &shelf[0], *spare = &shelf[1];
static int have, has_prev, has_next, focus = F_RESUME;
static const char *status;

static unsigned char cover[COVER_CAP];
static int cover_w, cover_h, cover_of = -1, covers_off;

static int W, G, sl, bl, tl, rule_y, foot_y;
static Rect card, top_area, box, switcher, resume, tile[TILES];

static int slen(const char *s) {
  int n = 0;
  while (s[n]) n++;
  return n;
}

static int append(char *out, int n, const char *s) {
  while (*s) out[n++] = *s++;
  out[n] = 0;
  return n;
}

static int put_int(char *out, int n, int v) {
  int place = 1;
  while (v / place >= 10) place *= 10;
  for (; place; place /= 10) out[n++] = (char)('0' + v / place % 10);
  out[n] = 0;
  return n;
}

static void text(int x, int y, int w, int h, const char *s, int font, int align, int lines, int flags) {
  dsn_text_box(x, y, w, h, s, slen(s), font, align, lines, flags);
}

static void set(Rect *r, int x, int y, int w, int h) {
  r->x = x, r->y = y, r->w = w, r->h = h;
}

static int hit(const Rect *r, int x, int y) {
  return x >= r->x && x < r->x + r->w && y >= r->y && y < r->y + r->h;
}

// Cut on a UTF-8 boundary so a long field never ends in half a character.
static void clip_field(char *s) {
  int n = slen(s);
  if (n <= FIELD_MAX) return;
  n = FIELD_MAX;
  while (n > 0 && ((unsigned char)s[n] & 0xc0) == 0x80) n--;
  s[n] = 0;
}

static const char *base_name(const char *path) {
  const char *b = path;
  for (const char *p = path; *p; p++)
    if (*p == '/' && p[1]) b = p + 1;
  return b;
}

// 1: a valid book in b. 0: end of shelf or a failed call. -1: an entry to skip.
static int read_entry(int i, Book *b) {
  const int n = dsn_recent_shelf((unsigned)i, 1, b->buf, REC - 1);
  if (n <= 0 || n >= REC) return 0;
  b->buf[n] = 0;
  char *field[3] = {b->buf, 0, 0};
  int f = 1;
  char *p = b->buf;
  for (; *p != '\n'; p++) {
    const unsigned char c = (unsigned char)*p;
    if (!c) return p - b->buf < n ? -1 : 0;
    if (c == '\t') {
      *p = 0;
      if (f < 3) field[f++] = p + 1;
    } else if (c < 0x20 || c == 0x7f) {
      return -1;
    }
  }
  *p = 0;
  if (p == b->buf || f < 3 || field[0][0] != '/' || slen(field[0]) > DSN_BOOK_PATH_MAX) return -1;
  clip_field(field[1]);
  clip_field(field[2]);
  b->path = field[0];
  b->title = field[1][0] ? field[1] : base_name(field[0]);
  b->author = field[2];
  const int pct = dsn_book_progress(b->path, slen(b->path));
  b->pct = pct >= 0 && pct <= 100 ? pct : -1;
  b->index = i;
  return 1;
}

static int find(int start, int step, Book *b) {
  for (int i = start, tries = 0; i >= 0 && tries < SKIP_MAX; i += step, tries++) {
    const int r = read_entry(i, b);
    if (r >= 0) return r;
  }
  return 0;
}

static int can_switch(void) {
  return have && (has_prev || has_next);
}

static void probe(void) {
  has_prev = cur->index > 0 && find(cur->index - 1, -1, spare);
  has_next = find(cur->index + 1, 1, spare);
  if (focus == F_SWITCH && !can_switch()) focus = F_RESUME;
}

static int switch_book(int step, int wrap) {
  if (!have) return 0;
  if (!find(cur->index + step, step, spare) && !(wrap && find(0, 1, spare))) return 0;
  if (spare->index == cur->index) return 0;
  Book *t = cur;
  cur = spare;
  spare = t;
  probe();
  return 1;
}

static void layout(void) {
  dsn_device_info info = {0};
  dsn_device(&info, sizeof info);
  const int h = dsn_screen_height(), gap = 10;
  W = dsn_screen_width();
  G = W / 20 < 16 ? 16 : W / 20;
  sl = dsn_line_height(DSN_FONT_SMALL);
  bl = dsn_line_height(DSN_FONT_BODY);
  tl = dsn_line_height(DSN_FONT_TITLE);
  int btn = bl + 20;
  if (btn < info.min_touch) btn = info.min_touch;
  const int pad = G * 2 / 3;

  rule_y = 8 + sl + tl + 8;
  foot_y = h - info.hint_height - sl - 8;
  const int grid_top = foot_y - 8 - 3 * btn - 2 * gap;
  set(&card, G, rule_y + pad, W - 2 * G, grid_top - pad - (rule_y + pad));
  const int col = (card.w - gap) / 2;
  for (int i = 0; i < TILES; i++) set(&tile[i], G + i % 2 * (col + gap), grid_top + i / 2 * (btn + gap), col, btn);

  const int ix = card.x + pad, iw = card.w - 2 * pad, iy = card.y + pad;
  set(&resume, ix, card.y + card.h - pad - btn, iw, btn);
  set(&switcher, ix, resume.y - gap - (bl + 16), iw, bl + 16);
  set(&top_area, ix, iy, iw, switcher.y - gap - iy);
  int bw = iw * 9 / 20, bh = top_area.h;
  if (bw * 4 / 3 < bh) bh = bw * 4 / 3;
  else bw = bh * 3 / 4;
  set(&box, ix, iy, bw, bh);
}

// The tallest cover request whose 3:4 bitmap still fits the buffer.
static int cover_request(void) {
  int h = box.h;
  while (h > 16 && 4 + (h * 3 / 4 + 7) / 8 * h > COVER_CAP) h -= 8;
  return h;
}

static void load_cover(void) {
  if (!have || covers_off || cover_of == cur->index || box.w < 24 || box.h < 32) return;
  cover_of = cur->index;
  cover_w = 0;
  int h = cover_request();
  for (int tries = 0; tries < 3 && h >= 16; tries++) {
    const int n = dsn_book_cover(cur->path, slen(cur->path), h, cover, COVER_CAP);
    if (n == DSN_ERR_UNAVAILABLE) {
      covers_off = 1;
      return;
    }
    if (n == DSN_ERR_TOO_BIG) {
      h = h * 3 / 4;
      continue;
    }
    if (n <= 4) return;
    const int w = cover[0] | cover[1] << 8, ch = cover[2] | cover[3] << 8;
    if (!w || !ch || (w + 7) / 8 * ch > n - 4) return;
    if (w > box.w || ch > box.h) {
      int fit = w > box.w ? h * box.w / w : h;
      if (ch > box.h && h * box.h / ch < fit) fit = h * box.h / ch;
      h = fit;
      continue;
    }
    cover_w = w;
    cover_h = ch;
    return;
  }
}

static int lines_for(const char *s, int font, int flags, int w, int max) {
  const int tw = (int)(dsn_measure_text(s, slen(s), font, flags) >> 16);
  const int n = w <= 0 || tw <= w ? 1 : (tw * 5 / 4 + w - 1) / w;
  return n > max ? max : n;
}

static void pill(const Rect *r, const char *label, int focused, int weight) {
  if (focused) dsn_fill_round(r->x, r->y, r->w, r->h, DSN_BLACK, r->h / 2, DSN_CORNERS_ALL);
  else dsn_stroke(r->x, r->y, r->w, r->h, DSN_BLACK, weight, r->h / 2, DSN_CORNERS_ALL);
  text(r->x + 8, r->y, r->w - 16, r->h, label, DSN_FONT_BODY, DSN_ALIGN_CENTER, 1,
       DSN_TEXT_BOLD | (focused ? DSN_TEXT_INVERTED : 0));
}

static void chevron(int cx, int cy, int s, int dir, int color) {
  dsn_triangle(cx - dir * s / 2, cy - s, cx - dir * s / 2, cy + s, cx + dir * s / 2, cy, color);
}

static void draw_cover(void) {
  if (box.w < 24 || box.h < 32) return;
  if (cover_w && cover_of == cur->index) {
    const int x = box.x + (box.w - cover_w) / 2, y = box.y + (box.h - cover_h) / 2;
    dsn_bitmap(x, y, cover_w, cover_h, cover + 4, (cover_w + 7) / 8 * cover_h, cover_w, cover_h, DSN_BITMAP_BW,
               DSN_BITMAP_CENTER, DSN_BLACK, 0);
    dsn_stroke(x - 1, y - 1, cover_w + 2, cover_h + 2, DSN_BLACK, 1, 0, 0);
    return;
  }
  dsn_stroke(box.x, box.y, box.w, box.h, DSN_BLACK, 2, 4, DSN_CORNERS_ALL);
  dsn_stroke(box.x + 6, box.y + 6, box.w - 12, box.h - 12, DSN_BLACK, 1, 2, DSN_CORNERS_ALL);
  text(box.x + 14, box.y + 14, box.w - 28, box.h - 28, cur->title, DSN_FONT_SMALL, DSN_ALIGN_CENTER, 5,
       DSN_TEXT_BOLD);
}

static void draw_book(void) {
  draw_cover();
  const int x = box.x + box.w + G * 2 / 3, w = top_area.x + top_area.w - x;
  const int bar_y = box.y + box.h - 12, progress_y = bar_y - 8 - sl;
  int y = top_area.y;
  int rows = (progress_y - y) / tl;
  const int n = lines_for(cur->title, DSN_FONT_TITLE, DSN_TEXT_BOLD, w, rows > 3 ? 3 : rows);
  text(x, y, w, n * tl, cur->title, DSN_FONT_TITLE, DSN_ALIGN_LEFT, n, DSN_TEXT_BOLD);
  y += n * tl + 6;
  if (cur->author[0] && y + bl <= progress_y) {
    const int m = lines_for(cur->author, DSN_FONT_BODY, 0, w, (progress_y - y) / bl >= 2 ? 2 : 1);
    text(x, y, w, m * bl, cur->author, DSN_FONT_BODY, DSN_ALIGN_LEFT, m, 0);
  }

  char line[16];
  if (cur->pct >= 0) append(line, put_int(line, 0, cur->pct), "% read");
  else append(line, 0, "Not started");
  text(x, progress_y, w, sl, line, DSN_FONT_SMALL, DSN_ALIGN_LEFT, 1, 0);
  if (cur->pct >= 0 && w > 40) {
    dsn_stroke(x, bar_y, w, 12, DSN_BLACK, 2, 6, DSN_CORNERS_ALL);
    const int fill = (w - 4) * cur->pct / 100;
    if (fill > 0) dsn_fill_round(x + 2, bar_y + 2, fill < 8 ? 8 : fill, 8, DSN_BLACK, 4, DSN_CORNERS_ALL);
  }

  if (!can_switch()) return;
  const Rect *r = &switcher;
  const int focused = focus == F_SWITCH, ink = focused ? DSN_WHITE : DSN_BLACK, cy = r->y + r->h / 2;
  if (focused) dsn_fill_round(r->x, r->y, r->w, r->h, DSN_BLACK, r->h / 2, DSN_CORNERS_ALL);
  else dsn_stroke(r->x, r->y, r->w, r->h, DSN_BLACK, 1, r->h / 2, DSN_CORNERS_ALL);
  char label[24];
  put_int(label, append(label, 0, "Recent "), cur->index + 1);
  text(r->x + r->h, r->y, r->w - 2 * r->h, r->h, label, DSN_FONT_SMALL, DSN_ALIGN_CENTER, 1,
       DSN_TEXT_BOLD | (focused ? DSN_TEXT_INVERTED : 0));
  if (has_prev) chevron(r->x + r->h / 2 + 4, cy, r->h / 4, -1, ink);
  if (has_next) chevron(r->x + r->w - r->h / 2 - 4, cy, r->h / 4, 1, ink);
}

static void draw_empty(void) {
  const int mid = top_area.y + (resume.y - 10 - top_area.y) / 2;
  text(top_area.x, mid - tl - 4, top_area.w, tl, "No books yet", DSN_FONT_TITLE, DSN_ALIGN_CENTER, 1, DSN_TEXT_BOLD);
  text(top_area.x, mid + 4, top_area.w, 3 * bl,
       "Add books to the SD card, find them in Discover, or send them with Phone setup.", DSN_FONT_BODY,
       DSN_ALIGN_CENTER, 3, 0);
}

static void draw(void) {
  dsn_clear();
  text(G, 8, W - 2 * G, sl, "ENVE POCKET", DSN_FONT_SMALL, DSN_ALIGN_LEFT, 1, DSN_TEXT_BOLD);
  text(G, 8 + sl, W - 2 * G, tl, "Hearth", DSN_FONT_TITLE, DSN_ALIGN_LEFT, 1, DSN_TEXT_BOLD);
  const int battery = dsn_battery();
  if (battery >= 0 && (battery & 0xff) <= 100) {
    char level[8];
    append(level, put_int(level, 0, battery & 0xff), "%");
    text(G, 8 + sl, W - 2 * G, tl, level, DSN_FONT_SMALL, DSN_ALIGN_RIGHT, 1, 0);
  }
  dsn_line(0, rule_y, W, rule_y, 1, DSN_BLACK);

  dsn_stroke(card.x, card.y, card.w, card.h, DSN_BLACK, 2, 18, DSN_CORNERS_ALL);
  if (have) draw_book();
  else draw_empty();
  const char *action = !have ? "Open library" : cur->pct > 0 ? "Continue reading" : "Start reading";
  pill(&resume, action, focus == F_RESUME, 3);
  for (int i = 0; i < TILES; i++) pill(&tile[i], tile_label[i], focus == F_TILE + i, 2);

  const char *line = status            ? status
                     : !have           ? "Phone setup adds books from your phone."
                     : can_switch()    ? "Swipe the card to see other recent books."
                                       : "Open Library to choose another book.";
  text(G, foot_y, W - 2 * G, sl, line, DSN_FONT_SMALL, DSN_ALIGN_CENTER, 1, 0);
  dsn_button_hints(hints, sizeof hints - 1);
  dsn_refresh();
}

// The open calls end the app on success, so reaching the return means it failed.
static int activate(int f) {
  if (f == F_SWITCH) return switch_book(1, 1);
  if (f == F_RESUME) {
    if (have) {
      dsn_open_book(cur->path, slen(cur->path));
      status = "This book could not be opened.";
    } else {
      dsn_open_home(DSN_HOME_LIBRARY);
      status = "Library is not available on this reader.";
    }
    return 1;
  }
  const int t = f - F_TILE;
  if (tile_dest[t] < 0) {
    dsn_open_app(insights_app, sizeof insights_app - 1);
    status = "Insights is not installed.";
  } else {
    dsn_open_home(tile_dest[t]);
    status = "That screen is not available on this reader.";
  }
  return 1;
}

static int move_focus(int step) {
  const int f = focus + step, lo = can_switch() ? F_SWITCH : F_RESUME;
  if (f < lo || f >= F_TILE + TILES) return 0;
  focus = f;
  return 1;
}

static int tap(int x, int y) {
  if (can_switch() && hit(&switcher, x, y)) return switch_book(x < switcher.x + switcher.w / 2 ? -1 : 1, 0);
  if (hit(&resume, x, y) || (have && hit(&top_area, x, y))) {
    focus = F_RESUME;
    return activate(F_RESUME);
  }
  for (int i = 0; i < TILES; i++)
    if (hit(&tile[i], x, y)) {
      focus = F_TILE + i;
      return activate(focus);
    }
  return 0;
}

int main(void) {
  layout();
  have = find(0, 1, cur);
  if (have) probe();
  if (have) load_cover();
  draw();
  for (;;) {
    const unsigned e = dsn_wait_event();
    const int type = (int)DSN_EV_TYPE(e), had_status = status != 0;
    int changed = 0;
    status = 0;
    switch (type) {
      case DSN_EV_BACK:
        return 0;
      case DSN_EV_PREV:
      case DSN_EV_NEXT: {
        const int step = type == DSN_EV_NEXT ? 1 : -1;
        changed = (e & DSN_EV_SIDEWAYS) ? switch_book(step, 0) : move_focus(step);
        break;
      }
      case DSN_EV_SWIPE_LEFT:
        changed = switch_book(1, 0);
        break;
      case DSN_EV_SWIPE_RIGHT:
        changed = switch_book(-1, 0);
        break;
      case DSN_EV_CONFIRM:
        changed = activate(focus);
        break;
      case DSN_EV_TAP:
        changed = tap((int)DSN_EV_X(e), (int)DSN_EV_Y(e));
        break;
      default:
        break;
    }
    if (!changed && !had_status) continue;
    if (have) load_cover();
    draw();
  }
}
