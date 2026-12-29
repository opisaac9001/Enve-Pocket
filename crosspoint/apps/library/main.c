#include "dessen.h"

#define REC (DSN_SHELF_RECORD_MAX + 1)
#define FIELD_MAX 255
#define PER 4
#define SCAN_MAX 1024
#define FAV_MAX 256
#define QUERY_MAX 64
#define COVER_CAP 4096

enum { FL_ALL, FL_READING, FL_UNREAD, FL_FAV, FILTERS };
enum { F_NATIVE, F_SEARCH, F_FILTER, F_CELL, F_PREV = F_CELL + PER, F_NEXT, FOCUS_END };

typedef struct {
  int x, y, w, h;
} Rect;

typedef struct {
  const char *path, *title, *author;
  int pct;
} Entry;

static const char *const filter_label[FILTERS] = {"All", "Reading", "Unread", "Favorites"};
static const char hints[] = "Exit\nSelect\nUp\nDown";
static const char prompt[] = "Search title or author";

static char scan[DSN_SHELF_PAGE_MAX * REC];
static unsigned short match[SCAN_MAX];
static int nmatch, total, page, filter, focus = F_CELL;
static char query[QUERY_MAX];
static const char *status;

static char rec[PER][REC];
static Entry book[PER];
static unsigned char cover[PER][COVER_CAP];
static int cover_w[PER], cover_h[PER], cover_of[PER] = {-1, -1, -1, -1}, covers_off;

static unsigned fav[FAV_MAX];
static int nfav, fav_len;
static char fav_path[96];

static int W, G, sl, bl, tl, rule_y, foot_y, pad, cw, ch;
static Rect native, search, seg, prev_r, next_r, pager, grid, cell[PER];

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

static unsigned hash(const char *s) {
  unsigned h = 0x811c9dc5u;
  while (*s) h = (h ^ (unsigned char)*s++) * 0x01000193u;
  return h;
}

static int is_fav(const char *path) {
  const unsigned h = hash(path);
  for (int i = 0; i < nfav; i++)
    if (fav[i] == h) return 1;
  return 0;
}

static int progress(const char *path) {
  const int p = dsn_book_progress(path, slen(path));
  return p >= 0 && p <= 100 ? p : -1;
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

static int parse(char *s, int len, Entry *e) {
  char *field[3] = {s, 0, 0};
  int f = 1;
  for (int i = 0; i < len; i++) {
    const unsigned char c = (unsigned char)s[i];
    if (c == '\t') {
      s[i] = 0;
      if (f < 3) field[f++] = s + i + 1;
    } else if (c < 0x20 || c == 0x7f) {
      return 0;
    }
  }
  if (f < 3 || field[0][0] != '/' || slen(field[0]) > DSN_BOOK_PATH_MAX) return 0;
  clip_field(field[1]);
  clip_field(field[2]);
  e->path = field[0];
  e->title = field[1][0] ? field[1] : base_name(field[0]);
  e->author = field[2];
  return 1;
}

static char lower(char c) {
  return c >= 'A' && c <= 'Z' ? (char)(c + 32) : c;
}

static int contains(const char *s, const char *q) {
  for (; *s; s++) {
    int i = 0;
    while (q[i] && lower(s[i]) == lower(q[i])) i++;
    if (!q[i]) return 1;
  }
  return 0;
}

static int wants(const Entry *e) {
  if (filter == FL_FAV && !is_fav(e->path)) return 0;
  if (filter == FL_READING || filter == FL_UNREAD) {
    const int p = progress(e->path);
    if (filter == FL_READING ? (p <= 0 || p >= 100) : p > 0) return 0;
  }
  return !query[0] || contains(e->title, query) || contains(e->author, query);
}

static int last_page(void) {
  return nmatch ? (nmatch - 1) / PER : 0;
}

// The tallest cover request whose 3:4 bitmap still fits a slot.
static int cover_request(void) {
  int h = ch;
  while (h > 16 && 4 + (h * 3 / 4 + 7) / 8 * h > COVER_CAP) h -= 8;
  return h;
}

static void load_cover(int k, int id) {
  cover_of[k] = id;
  cover_w[k] = 0;
  if (covers_off || cw < 24 || ch < 32) return;
  const char *path = book[k].path;
  unsigned char *px = cover[k];
  int h = cover_request();
  for (int tries = 0; tries < 3 && h >= 16; tries++) {
    const int n = dsn_book_cover(path, slen(path), h, px, COVER_CAP);
    if (n == DSN_ERR_UNAVAILABLE) {
      covers_off = 1;
      return;
    }
    if (n == DSN_ERR_TOO_BIG) {
      h = h * 3 / 4;
      continue;
    }
    if (n <= 4) return;
    const int w = px[0] | px[1] << 8, bh = px[2] | px[3] << 8;
    if (!w || !bh || (w + 7) / 8 * bh > n - 4) return;
    if (w > cw || bh > ch) {
      int fit = w > cw ? h * cw / w : h;
      if (bh > ch && h * ch / bh < fit) fit = h * ch / bh;
      h = fit;
      continue;
    }
    cover_w[k] = w;
    cover_h[k] = bh;
    return;
  }
}

static void load_page(void) {
  for (int k = 0; k < PER; k++) {
    const int i = page * PER + k;
    Entry *b = &book[k];
    b->path = 0;
    if (i >= nmatch) continue;
    const int n = dsn_recent_shelf(match[i], 1, rec[k], REC - 1);
    if (n <= 0 || n >= REC) continue;
    int len = 0;
    while (len < n && rec[k][len] != '\n') len++;
    rec[k][len] = 0;
    if (!parse(rec[k], len, b)) continue;
    b->pct = progress(b->path);
    if (cover_of[k] != match[i]) load_cover(k, match[i]);
  }
}

static int valid(int f) {
  if (f >= F_CELL && f < F_CELL + PER) return book[f - F_CELL].path != 0;
  if (f == F_PREV) return page > 0;
  if (f == F_NEXT) return page < last_page();
  return f >= 0 && f < FOCUS_END;
}

static int move_focus(int step) {
  for (int f = focus + step; f >= 0 && f < FOCUS_END; f += step)
    if (valid(f)) {
      focus = f;
      return 1;
    }
  return 0;
}

static void fix_focus(void) {
  if (!valid(focus) && !move_focus(-1)) move_focus(1);
}

// Matches are kept as shelf indexes, so only the visible page holds records.
static void rebuild(void) {
  nmatch = total = 0;
  for (int first = 0; first < SCAN_MAX;) {
    const int n = dsn_recent_shelf((unsigned)first, DSN_SHELF_PAGE_MAX, scan, sizeof scan - 1);
    if (n <= 0 || n >= (int)sizeof scan) break;
    int rows = 0;
    for (int at = 0; at < n && first + rows < SCAN_MAX; rows++) {
      int end = at;
      while (end < n && scan[end] != '\n') end++;
      scan[end] = 0;
      Entry e;
      if (parse(scan + at, end - at, &e)) {
        total++;
        if (wants(&e)) match[nmatch++] = (unsigned short)(first + rows);
      }
      at = end + 1;
    }
    if (!rows) break;
    first += rows;
  }
  if (page > last_page()) page = last_page();
  load_page();
  fix_focus();
}

static int set_filter(int i) {
  if (i != filter) {
    filter = i;
    page = 0;
    rebuild();
  }
  return 1;
}

static int turn(int step) {
  const int p = page + step;
  if (p < 0 || p > last_page()) return 0;
  page = p;
  load_page();
  fix_focus();
  return 1;
}

static int ask(void) {
  char in[QUERY_MAX];
  const int n = dsn_text_input(prompt, sizeof prompt - 1, in, sizeof in - 1);
  if (n < 0) return 1;
  int a = 0, b = n < QUERY_MAX - 1 ? n : QUERY_MAX - 1, i = 0;
  while (a < b && in[a] == ' ') a++;
  while (b > a && in[b - 1] == ' ') b--;
  for (; a < b; a++) query[i++] = in[a];
  query[i] = 0;
  page = 0;
  rebuild();
  return 1;
}

static int flip(unsigned h) {
  for (int i = 0; i < nfav; i++)
    if (fav[i] == h) {
      fav[i] = fav[--nfav];
      return 0;
    }
  if (nfav == FAV_MAX) return -1;
  fav[nfav++] = h;
  return 1;
}

static int toggle_fav(int k) {
  if (!book[k].path) return 0;
  const unsigned h = hash(book[k].path);
  const int r = fav_len > 0 ? flip(h) : -1;
  if (r < 0) {
    status = fav_len > 0 ? "Favorites is full." : "Favorites cannot be saved on this reader.";
    return 1;
  }
  const int saved = nfav ? dsn_fs_write(fav_path, fav_len, fav, nfav * (int)sizeof fav[0])
                         : dsn_fs_delete(fav_path, fav_len);
  if (saved < 0) {
    flip(h);
    status = "Favorites could not be saved.";
    return 1;
  }
  status = r ? "Added to Favorites." : "Removed from Favorites.";
  if (filter == FL_FAV) rebuild();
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

  rule_y = 8 + sl + tl + 8;
  if (rule_y < btn + 8) rule_y = btn + 8;
  set(&native, W - G - W / 4, (rule_y - btn) / 2, W / 4, btn);
  set(&search, G, rule_y + gap + 2, W - 2 * G, btn);
  set(&seg, G, search.y + btn + gap, W - 2 * G, btn);

  foot_y = h - info.hint_height - sl - 8;
  const int py = foot_y - 8 - btn, pw = (W - 2 * G) / 4;
  set(&prev_r, G, py, pw, btn);
  set(&next_r, W - G - pw, py, pw, btn);
  set(&pager, G + pw, py, W - 2 * G - 2 * pw, btn);
  const int gy = seg.y + btn + gap + 4;
  set(&grid, G, gy, W - 2 * G, py - gap - gy);

  const int colw = (grid.w - gap) / 2, rowh = (grid.h - gap) / 2;
  for (int k = 0; k < PER; k++) set(&cell[k], grid.x + k % 2 * (colw + gap), grid.y + k / 2 * (rowh + gap), colw, rowh);
  pad = 8;
  ch = rowh - 2 * pad - 12 - 2 * bl - sl;
  cw = colw - 2 * pad;
  if (cw > ch * 3 / 4) cw = ch * 3 / 4;
  else ch = cw * 4 / 3;
}

static int lines_for(const char *s, int font, int flags, int w, int max) {
  const int tw = (int)(dsn_measure_text(s, slen(s), font, flags) >> 16);
  const int n = w <= 0 || tw <= w ? 1 : (tw * 5 / 4 + w - 1) / w;
  return n > max ? max : n;
}

static void chevron(int cx, int cy, int s, int dir, int color) {
  dsn_triangle(cx - dir * s / 2, cy - s, cx - dir * s / 2, cy + s, cx + dir * s / 2, cy, color);
}

static void frame(const Rect *r, int focused, int weight) {
  if (focused) dsn_fill_round(r->x, r->y, r->w, r->h, DSN_BLACK, r->h / 2, DSN_CORNERS_ALL);
  else dsn_stroke(r->x, r->y, r->w, r->h, DSN_BLACK, weight, r->h / 2, DSN_CORNERS_ALL);
}

static void pill(const Rect *r, const char *label, int focused, int dir) {
  frame(r, focused, 2);
  const int inset = dir ? r->h * 3 / 4 : 8, cy = r->y + r->h / 2;
  if (dir < 0) chevron(r->x + r->h / 2, cy, r->h / 6, -1, focused ? DSN_WHITE : DSN_BLACK);
  if (dir > 0) chevron(r->x + r->w - r->h / 2, cy, r->h / 6, 1, focused ? DSN_WHITE : DSN_BLACK);
  text(r->x + (dir < 0 ? inset : 8), r->y, r->w - inset - 8, r->h, label, DSN_FONT_BODY, DSN_ALIGN_CENTER, 1,
       DSN_TEXT_BOLD | (focused ? DSN_TEXT_INVERTED : 0));
}

static void draw_search(void) {
  const Rect *r = &search;
  const int f = focus == F_SEARCH, ink = f ? DSN_WHITE : DSN_BLACK, s = r->h * 2 / 5;
  const int lx = r->x + r->h / 2 - s / 2, ly = r->y + (r->h - s) / 2 - 2;
  frame(r, f, 2);
  dsn_stroke(lx, ly, s, s, ink, 2, s / 2, DSN_CORNERS_ALL);
  dsn_line(lx + s * 5 / 6, ly + s * 5 / 6, lx + s * 6 / 5, ly + s * 6 / 5, 2, ink);
  text(r->x + r->h, r->y, r->w - r->h - r->h / 2, r->h, query[0] ? query : prompt, DSN_FONT_BODY, DSN_ALIGN_LEFT, 1,
       (query[0] ? DSN_TEXT_BOLD : 0) | (f ? DSN_TEXT_INVERTED : 0));
}

static void draw_filters(void) {
  const Rect *r = &seg;
  const int sw = r->w / FILTERS;
  dsn_stroke(r->x, r->y, r->w, r->h, DSN_BLACK, focus == F_FILTER ? 3 : 1, r->h / 2, DSN_CORNERS_ALL);
  for (int i = 0; i < FILTERS; i++) {
    const int x = r->x + i * sw, w = i == FILTERS - 1 ? r->w - i * sw : sw, on = i == filter;
    if (on) dsn_fill_round(x + 4, r->y + 4, w - 8, r->h - 8, DSN_BLACK, (r->h - 8) / 2, DSN_CORNERS_ALL);
    text(x + 6, r->y, w - 12, r->h, filter_label[i], DSN_FONT_SMALL, DSN_ALIGN_CENTER, 1,
         DSN_TEXT_BOLD | (on ? DSN_TEXT_INVERTED : 0));
  }
}

static void ribbon(int x, int y, int w, int h) {
  dsn_fill(x - 2, y, w + 4, h + 2, DSN_WHITE);
  dsn_fill(x, y, w, h, DSN_BLACK);
  dsn_triangle(x, y + h, x + w, y + h, x + w / 2, y + h - w / 2, DSN_WHITE);
}

static void draw_cell(int k) {
  const Entry *b = &book[k];
  if (!b->path) return;
  const Rect *r = &cell[k];
  if (focus == F_CELL + k) dsn_stroke(r->x, r->y, r->w, r->h, DSN_BLACK, 3, 12, DSN_CORNERS_ALL);
  const int bx = r->x + (r->w - cw) / 2, by = r->y + pad;
  if (cw >= 36 && ch >= 48) {
    int x = bx, y = by, w = cw, h = ch;
    if (cover_w[k] && cover_of[k] == match[page * PER + k]) {
      w = cover_w[k], h = cover_h[k], x = bx + (cw - w) / 2, y = by + (ch - h) / 2;
      dsn_bitmap(x, y, w, h, cover[k] + 4, (w + 7) / 8 * h, w, h, DSN_BITMAP_BW, DSN_BITMAP_CENTER, DSN_BLACK, 0);
      dsn_stroke(x - 1, y - 1, w + 2, h + 2, DSN_BLACK, 1, 0, 0);
    } else {
      const int mid = by + ch / 2;
      dsn_stroke(bx, by, cw, ch, DSN_BLACK, 2, 4, DSN_CORNERS_ALL);
      dsn_stroke(bx + 5, by + 5, cw - 10, ch - 10, DSN_BLACK, 1, 2, DSN_CORNERS_ALL);
      dsn_line(bx + 14, by + 12, bx + 14, by + ch - 12, 2, DSN_BLACK);
      dsn_fill(bx + 20, mid - 3, cw - 32, 6, DSN_BLACK);
      dsn_line(bx + 20, mid + 6, bx + cw - 12, mid + 6, 1, DSN_BLACK);
    }
    if (is_fav(b->path)) ribbon(x + w - G - 4, y, G * 2 / 3, G);
  }
  int y = by + ch + 4;
  if (b->pct > 0) {
    const int fill = cw * b->pct / 100;
    dsn_line(bx, y + 2, bx + cw, y + 2, 1, DSN_BLACK);
    dsn_fill(bx, y, fill < 4 ? 4 : fill, 5, DSN_BLACK);
  }
  y += 8;
  const int tx = r->x + pad, tw = r->w - 2 * pad, n = lines_for(b->title, DSN_FONT_BODY, DSN_TEXT_BOLD, tw, 2);
  text(tx, y, tw, n * bl, b->title, DSN_FONT_BODY, DSN_ALIGN_CENTER, n, DSN_TEXT_BOLD);
  if (b->author[0]) text(tx, y + n * bl + 2, tw, sl, b->author, DSN_FONT_SMALL, DSN_ALIGN_CENTER, 1, 0);
}

static void draw_empty(void) {
  const char *head = "Nothing matches", *body = "Try another search or filter.";
  if (!total) head = "No books yet", body = "Open Index to refresh the library, or add books to the SD card.";
  else if (filter == FL_FAV && !query[0]) head = "No favorites yet", body = "Hold a book to add it to Favorites.";
  const int mid = grid.y + grid.h / 2;
  text(grid.x, mid - tl - 4, grid.w, tl, head, DSN_FONT_TITLE, DSN_ALIGN_CENTER, 1, DSN_TEXT_BOLD);
  text(grid.x, mid + 4, grid.w, 3 * bl, body, DSN_FONT_BODY, DSN_ALIGN_CENTER, 3, 0);
}

static void draw(void) {
  dsn_clear();
  text(G, 8, W - 2 * G, sl, "ENVE POCKET", DSN_FONT_SMALL, DSN_ALIGN_LEFT, 1, DSN_TEXT_BOLD);
  text(G, 8 + sl, native.x - G - 8, tl, "Library", DSN_FONT_TITLE, DSN_ALIGN_LEFT, 1, DSN_TEXT_BOLD);
  pill(&native, "Index", focus == F_NATIVE, 0);
  dsn_line(0, rule_y, W, rule_y, 1, DSN_BLACK);
  draw_search();
  draw_filters();
  if (nmatch)
    for (int k = 0; k < PER; k++) draw_cell(k);
  else
    draw_empty();

  char line[64];
  if (nmatch > PER) {
    put_int(line, append(line, put_int(line, append(line, 0, "Page "), page + 1), " of "), last_page() + 1);
    text(pager.x, pager.y, pager.w, pager.h, line, DSN_FONT_SMALL, DSN_ALIGN_CENTER, 1, DSN_TEXT_BOLD);
  }
  if (valid(F_PREV)) pill(&prev_r, "Prev", focus == F_PREV, -1);
  if (valid(F_NEXT)) pill(&next_r, "Next", focus == F_NEXT, 1);

  const char *msg = status;
  if (!msg && nmatch) {
    const int n = append(line, put_int(line, 0, nmatch), nmatch == 1 ? " book. " : " books. ");
    append(line, n, query[0] || filter ? "Back shows all." : "Hold one to favorite it.");
    msg = line;
  }
  if (msg) text(G, foot_y, W - 2 * G, sl, msg, DSN_FONT_SMALL, DSN_ALIGN_CENTER, 1, 0);
  dsn_button_hints(hints, sizeof hints - 1);
  dsn_refresh();
}

// The open calls end the app on success, so reaching the status means it failed.
static int activate(int f) {
  switch (f) {
    case F_NATIVE:
      dsn_open_home(DSN_HOME_LIBRARY);
      status = "Library is not available on this reader.";
      return 1;
    case F_SEARCH:
      return ask();
    case F_FILTER:
      return set_filter((filter + 1) % FILTERS);
    case F_PREV:
      return turn(-1);
    case F_NEXT:
      return turn(1);
    default:
      dsn_open_book(book[f - F_CELL].path, slen(book[f - F_CELL].path));
      status = "This book could not be opened.";
      return 1;
  }
}

static int tap(int x, int y, int held) {
  for (int k = 0; k < PER; k++)
    if (book[k].path && hit(&cell[k], x, y)) {
      focus = F_CELL + k;
      return held ? toggle_fav(k) : activate(focus);
    }
  if (held) return 0;
  if (hit(&seg, x, y)) {
    const int i = (x - seg.x) * FILTERS / seg.w;
    focus = F_FILTER;
    return set_filter(i < FILTERS ? i : FILTERS - 1);
  }
  static const int order[] = {F_NATIVE, F_SEARCH, F_PREV, F_NEXT};
  static const Rect *const area[] = {&native, &search, &prev_r, &next_r};
  for (int i = 0; i < 4; i++)
    if (valid(order[i]) && hit(area[i], x, y)) {
      focus = order[i];
      return activate(focus);
    }
  return 0;
}

int main(void) {
  layout();
  fav_len = dsn_config_path("favorites", fav_path, sizeof fav_path);
  if (fav_len > 0) {
    const int n = dsn_fs_read(fav_path, fav_len, fav, sizeof fav);
    nfav = n > 0 ? n / (int)sizeof fav[0] : 0;
  }
  rebuild();
  if (!total) focus = F_NATIVE;
  draw();
  for (;;) {
    const unsigned e = dsn_wait_event();
    const int type = (int)DSN_EV_TYPE(e), had_status = status != 0;
    int changed = 0;
    status = 0;
    switch (type) {
      case DSN_EV_BACK:
        if (!query[0] && !filter) return 0;
        query[0] = 0;
        filter = FL_ALL;
        page = 0;
        rebuild();
        changed = 1;
        break;
      case DSN_EV_PREV:
      case DSN_EV_NEXT: {
        const int step = type == DSN_EV_NEXT ? 1 : -1;
        changed = (e & DSN_EV_SIDEWAYS) ? turn(step) : move_focus(step);
        break;
      }
      case DSN_EV_SWIPE_LEFT:
        changed = turn(1);
        break;
      case DSN_EV_SWIPE_RIGHT:
        changed = turn(-1);
        break;
      case DSN_EV_CONFIRM:
        changed = ((e & DSN_EV_HELD) && focus >= F_CELL && focus < F_CELL + PER) ? toggle_fav(focus - F_CELL)
                                                                                  : activate(focus);
        break;
      case DSN_EV_TAP:
      case DSN_EV_LONG_PRESS:
        changed = tap((int)DSN_EV_X(e), (int)DSN_EV_Y(e), type == DSN_EV_LONG_PRESS);
        break;
      default:
        break;
    }
    if (changed || had_status) draw();
  }
}
