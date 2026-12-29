#include "dessen.h"

static const char logPath[] = "/.crosspoint/reading_sessions.jsonl";
static unsigned seconds[24], total, sessions, latest;
static unsigned char active[65536 / 8];
static char block[4096], line[2048];

static unsigned number(const char *row, const char *key, int *negative) {
    for (; *row; row++) {
        int i = 0;
        while (key[i] && row[i] == key[i]) i++;
        if (key[i]) continue;
        row += i;
        if (*row == '-') {
            if (!negative) return 0;
            *negative = 1;
            row++;
        }
        unsigned n = 0;
        while (*row >= '0' && *row <= '9') {
            unsigned digit = *row++ - '0';
            if (n > (0xffffffffu - digit) / 10) return 0;
            n = n * 10 + digit;
        }
        return n;
    }
    return 0;
}

static void record(void) {
    unsigned start = number(line, "\"start\":", 0);
    unsigned duration = number(line, "\"secs\":", 0);
    int west = 0;
    unsigned offset = number(line, "\"tz\":", &west);
    if (start < 946684800 || start > 0xf0000000 || !duration || duration > 604800 ||
        offset > (west ? 720u : 840u) || duration > 0xffffffffu - total) return;
    unsigned local = west ? start - offset * 60 : start + offset * 60;
    unsigned day = local / 86400;
    if (day > latest) latest = day;
    active[day / 8] |= 1u << (day % 8);
    seconds[local / 3600 % 24] += duration;
    sessions++;
    total += duration;
}

static int load(void) {
    unsigned offset = 0, used = 0;
    for (;;) {
        int n = dsn_fs_read_at(logPath, sizeof logPath - 1, offset, block, sizeof block);
        if (n <= 0) return n;
        for (int i = 0; i < n; i++) {
            if (block[i] == '\n') {
                if (used && used < sizeof line && line[used - 1] == '}') {
                    line[used] = 0;
                    record();
                }
                used = 0;
            } else if (used < sizeof line) line[used++] = block[i];
        }
        offset += n;
    }
}

static void label(int x, int y, int width, const char *s, int font, int align) {
    int len = 0;
    while (s[len]) len++;
    dsn_text_box(x, y, width, dsn_line_height(font), s, len, font, align, 1, 0);
}

static void metric(int w, int y, const char *name, unsigned n) {
    char digits[11] = {0};
    int at = 10;
    do {
        digits[--at] = '0' + n % 10;
        n /= 10;
    } while (n);
    label(28, y, w * 2 / 3, name, DSN_FONT_BODY, DSN_ALIGN_LEFT);
    label(0, y, w - 28, digits + at, DSN_FONT_TITLE, DSN_ALIGN_RIGHT);
}

int main(void) {
    int w = dsn_screen_width(), h = dsn_screen_height();
    int result = load();
    dsn_clear();
    label(28, 24, w - 56, "enve   /   Insights", DSN_FONT_TITLE, DSN_ALIGN_LEFT);
    dsn_line(28, 82, w - 28, 82, 2, DSN_BLACK);
    if (sessions && result == 0) {
        unsigned streak = 0, peak = 1;
        for (unsigned d = latest; d && (active[d / 8] & (1u << (d % 8))); d--) streak++;
        metric(w, h * 15 / 100, "Minutes read", total / 60);
        metric(w, h * 26 / 100, "Sessions", sessions);
        metric(w, h * 37 / 100, "Latest streak (days)", streak);
        label(28, h / 2, w - 56, "Reading by hour", DSN_FONT_BODY, DSN_ALIGN_LEFT);
        for (int i = 0; i < 24; i++) if (seconds[i] > peak) peak = seconds[i];
        int base = h * 77 / 100;
        for (int i = 0; i < 24; i++) {
            int x = 28 + (w - 56) * i / 24;
            int height = seconds[i] / (peak / (h / 6) + 1);
            if (seconds[i] && height < 3) height = 3;
            if (height) dsn_fill(x, base - height, (w - 56) / 24 - 3, height, DSN_BLACK);
        }
        dsn_line(28, base, w - 28, base, 1, DSN_BLACK);
        label(28, base + 8, w - 56, "Midnight", DSN_FONT_SMALL, DSN_ALIGN_LEFT);
        label(28, base + 8, w - 56, "Noon", DSN_FONT_SMALL, DSN_ALIGN_CENTER);
        label(28, base + 8, w - 56, "11 pm", DSN_FONT_SMALL, DSN_ALIGN_RIGHT);
    } else {
        label(20, h / 2, w - 40, result < 0 ? "No readable session log" : "No sessions yet",
              DSN_FONT_BODY, DSN_ALIGN_CENTER);
    }
    label(0, h - 64, w, "Back to Hearth", DSN_FONT_BODY, DSN_ALIGN_CENTER);
    dsn_refresh();
    for (;;) {
        int event = DSN_EV_TYPE(dsn_wait_event());
        if (event == DSN_EV_TAP || event == DSN_EV_CONFIRM || event == DSN_EV_BACK) return 0;
    }
}
