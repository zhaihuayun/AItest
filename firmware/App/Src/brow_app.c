#include "brow_app.h"

#include "brow_calib.h"
#include "brow_detect.h"
#include "brow_proto.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void send_buf(brow_app_t *app)
{
  if (brow_proto_finish(app->out, sizeof app->out) < 0) {
    return;
  }
  if (app->port.write != 0) {
    app->port.write(app->port.user, (const uint8_t *)app->out, strlen(app->out));
  }
}

static void say_ok(brow_app_t *app, const char *name)
{
  int n;
  if (app->quiet) {
    return;
  }
  n = snprintf(app->out, sizeof app->out, "$OK,%s", name);
  if (n > 0 && (size_t)n < sizeof app->out) {
    send_buf(app);
  }
}

static void say_err(brow_app_t *app, const char *code)
{
  int n;
  if (app->quiet) {
    return;
  }
  n = snprintf(app->out, sizeof app->out, "$ERR,%s", code);
  if (n > 0 && (size_t)n < sizeof app->out) {
    send_buf(app);
  }
}

static void say_plain(brow_app_t *app, const char *text)
{
  if (app->quiet || app->port.write == 0) {
    return;
  }
  app->port.write(app->port.user, (const uint8_t *)text, strlen(text));
}

static void ann_reset(brow_ann_t *ann)
{
  ann->side = BROW_SIDE_NONE;
  ann->head.x = ann->head.y = -1;
  ann->arch.x = ann->arch.y = -1;
  ann->tail.x = ann->tail.y = -1;
}

static int ann_complete(const brow_ann_t *ann)
{
  return ann->side != BROW_SIDE_NONE &&
         ann->head.x >= 0 && ann->head.y >= 0 &&
         ann->arch.x >= 0 && ann->arch.y >= 0 &&
         ann->tail.x >= 0 && ann->tail.y >= 0;
}

static void draw_pt(brow_app_t *app, int16_t x, int16_t y, int kind)
{
  if (app->port.draw != 0 && x >= 0 && y >= 0) {
    app->port.draw(app->port.user, x, y, kind);
  }
}

static int grab(brow_app_t *app, int force)
{
  int rc;
  if (!force && app->frozen && app->have_frame) {
    return 0;
  }
  if (app->port.capture == 0) {
    return -1;
  }
  rc = app->port.capture(app->port.user, app->gray, app->w, app->h);
  if (rc != 0) {
    return -1;
  }
  app->have_frame = 1;
  return 0;
}

static void emit_brow(brow_app_t *app, const brow_pose_t *pose)
{
  app->seq++;
  app->last_pose = *pose;
  if (brow_proto_brow(app->out, sizeof app->out, app->seq, pose, app->w, app->h) > 0 &&
      app->port.write != 0) {
    app->port.write(app->port.user, (const uint8_t *)app->out, strlen(app->out));
  }
}

static void emit_none(brow_app_t *app)
{
  brow_pose_t none;
  memset(&none, 0, sizeof none);
  none.side = BROW_SIDE_NONE;
  emit_brow(app, &none);
}

static void run_detect(brow_app_t *app, int force_grab)
{
  brow_image_t img;
  brow_work_t work;
  brow_pose_t pose;
  int rc;

  if (grab(app, force_grab) != 0) {
    emit_none(app);
    say_err(app, "capture");
    return;
  }
  img.gray = app->gray;
  img.w = app->w;
  img.h = app->h;
  img.stride = app->w;
  work.label = app->use_cc ? app->label : 0;
  work.queue = app->queue;
  work.queue_cap = app->queue_cap;
  memset(&pose, 0, sizeof pose);
  rc = brow_detect_gray(&img, &app->cfg, app->use_cc ? &work : 0, &pose, &app->stats);
  if (rc != 0 || !pose.found) {
    if (rc != 0) {
      app->stats.reason = BROW_REJECT_WORK;
    }
    emit_none(app);
    return;
  }
  brow_calib_apply(&app->calib, &pose, app->flip_when_front);
  emit_brow(app, &pose);
  draw_pt(app, pose.head.x, pose.head.y, 1);
  draw_pt(app, pose.arch.x, pose.arch.y, 2);
  draw_pt(app, pose.tail.x, pose.tail.y, 3);
}

static int parse_int(const char *s, int *out)
{
  char *end = 0;
  long v;
  if (s == 0 || *s == '\0') {
    return -1;
  }
  v = strtol(s, &end, 10);
  if (end == s || *end != '\0' || v < -32768L || v > 32767L) {
    return -1;
  }
  *out = (int)v;
  return 0;
}

static int parse_float(const char *s, float *out)
{
  char *end = 0;
  float v;
  if (s == 0 || *s == '\0') {
    return -1;
  }
  v = strtof(s, &end);
  if (end == s || *end != '\0') {
    return -1;
  }
  *out = v;
  return 0;
}

static void upper_copy(char *s)
{
  for (; *s != '\0'; s++) {
    *s = (char)toupper((unsigned char)*s);
  }
}

static int split_words(char *line, char **av, int maxn)
{
  int n = 0;
  char *p = line;
  while (*p != '\0' && n < maxn) {
    while (*p == ' ' || *p == '\t') {
      p++;
    }
    if (*p == '\0') {
      break;
    }
    av[n++] = p;
    while (*p != '\0' && *p != ' ' && *p != '\t') {
      p++;
    }
    if (*p != '\0') {
      *p = '\0';
      p++;
    }
  }
  return n;
}

static int in_image(const brow_app_t *app, int x, int y)
{
  return x >= 0 && y >= 0 && x < (int)app->w && y < (int)app->h;
}

static brow_point_t *point_slot(brow_app_t *app, char which)
{
  if (which == 'H') {
    return &app->ann.head;
  }
  if (which == 'A') {
    return &app->ann.arch;
  }
  if (which == 'T') {
    return &app->ann.tail;
  }
  return 0;
}

static int kind_of(char which)
{
  if (which == 'H') {
    return 1;
  }
  if (which == 'A') {
    return 2;
  }
  return 3;
}

static void emit_ann(brow_app_t *app, uint32_t id)
{
  if (brow_proto_ann(app->out, sizeof app->out, id, &app->ann, app->w, app->h) > 0 &&
      app->port.write != 0) {
    app->port.write(app->port.user, (const uint8_t *)app->out, strlen(app->out));
  }
}

static void handle_line(brow_app_t *app, char *line)
{
  char *av[12];
  int argc;
  int x, y;

  argc = split_words(line, av, 12);
  if (argc <= 0) {
    return;
  }
  upper_copy(av[0]);

  if (strcmp(av[0], "HELP") == 0) {
    say_plain(app,
              "MODE ANNOTATE|LINE\r\n"
              "CAP  LIVE  IMG\r\n"
              "SIDE F|B   CUR x y   MARK H|A|T [x y]   CLEAR  COMMIT  DUMP\r\n"
              "DETECT  ONCE  RUN  STOP  INFO  QUIET 0|1  SKIP n\r\n"
              "THR n  TEX n  POLAR DARK|LIGHT  CC 0|1  FLIP 0|1\r\n"
              "CAL ax bx cx ay by cy zf zb rz\r\n"
              "PING  VER\r\n");
    return;
  }
  if (strcmp(av[0], "PING") == 0) {
    say_ok(app, "PING");
    return;
  }
  if (strcmp(av[0], "VER") == 0) {
    snprintf(app->out, sizeof app->out, "$VER,%s", BROW_FW_VERSION);
    send_buf(app);
    return;
  }
  if (strcmp(av[0], "QUIET") == 0) {
    if (argc != 2 || (strcmp(av[1], "0") != 0 && strcmp(av[1], "1") != 0)) {
      say_err(app, "quiet");
      return;
    }
    say_ok(app, "QUIET");
    app->quiet = (uint8_t)(av[1][0] == '1');
    return;
  }
  if (strcmp(av[0], "MODE") == 0) {
    if (argc == 1) {
      snprintf(app->out, sizeof app->out, "$MODE,%s",
               app->mode == BROW_MODE_LINE ? "LINE" : "ANNOTATE");
      send_buf(app);
      return;
    }
    upper_copy(av[1]);
    if (strcmp(av[1], "LINE") == 0) {
      app->mode = BROW_MODE_LINE;
    } else if (strcmp(av[1], "ANNOTATE") == 0) {
      app->mode = BROW_MODE_ANNOTATE;
      app->running = 0;
    } else {
      say_err(app, "mode");
      return;
    }
    say_ok(app, "MODE");
    return;
  }
  if (strcmp(av[0], "CAP") == 0) {
    if (grab(app, 1) != 0) {
      say_err(app, "capture");
      return;
    }
    app->frozen = 1;
    snprintf(app->out, sizeof app->out, "$CAP,%u,%u", (unsigned)app->w, (unsigned)app->h);
    send_buf(app);
    return;
  }
  if (strcmp(av[0], "LIVE") == 0) {
    app->frozen = 0;
    say_ok(app, "LIVE");
    return;
  }
  if (strcmp(av[0], "IMG") == 0) {
    char hdr[40];
    int n;
    if (app->mode == BROW_MODE_LINE && app->running) {
      say_err(app, "busy");
      return;
    }
    if (!app->have_frame) {
      say_err(app, "frame");
      return;
    }
    n = snprintf(hdr, sizeof hdr, "$IMG,%u,%u\r\n", (unsigned)app->w, (unsigned)app->h);
    if (n > 0 && app->port.write != 0) {
      app->port.write(app->port.user, (const uint8_t *)hdr, (size_t)n);
      app->port.write(app->port.user, app->gray, (size_t)app->w * (size_t)app->h);
      app->port.write(app->port.user, (const uint8_t *)"$IMG,END\r\n", 10);
    }
    return;
  }
  if (strcmp(av[0], "SIDE") == 0) {
    if (argc != 2) {
      say_err(app, "side");
      return;
    }
    upper_copy(av[1]);
    if (av[1][0] == 'F') {
      app->ann.side = BROW_SIDE_FRONT;
    } else if (av[1][0] == 'B') {
      app->ann.side = BROW_SIDE_BACK;
    } else {
      say_err(app, "side");
      return;
    }
    say_ok(app, "SIDE");
    return;
  }
  if (strcmp(av[0], "CUR") == 0) {
    if (argc != 3 || parse_int(av[1], &x) != 0 || parse_int(av[2], &y) != 0 ||
        !in_image(app, x, y)) {
      say_err(app, "cur");
      return;
    }
    app->cur_x = (int16_t)x;
    app->cur_y = (int16_t)y;
    draw_pt(app, app->cur_x, app->cur_y, 0);
    say_ok(app, "CUR");
    return;
  }
  if (strcmp(av[0], "MARK") == 0) {
    brow_point_t *slot;
    char which;
    if (argc != 2 && argc != 4) {
      say_err(app, "mark");
      return;
    }
    upper_copy(av[1]);
    which = av[1][0];
    slot = point_slot(app, which);
    if (slot == 0 || av[1][1] != '\0') {
      say_err(app, "mark");
      return;
    }
    if (argc == 4) {
      if (parse_int(av[2], &x) != 0 || parse_int(av[3], &y) != 0 || !in_image(app, x, y)) {
        say_err(app, "mark");
        return;
      }
      app->cur_x = (int16_t)x;
      app->cur_y = (int16_t)y;
    }
    if (app->cur_x < 0 || app->cur_y < 0) {
      say_err(app, "cur");
      return;
    }
    slot->x = app->cur_x;
    slot->y = app->cur_y;
    draw_pt(app, slot->x, slot->y, kind_of(which));
    say_ok(app, "MARK");
    return;
  }
  if (strcmp(av[0], "CLEAR") == 0) {
    ann_reset(&app->ann);
    say_ok(app, "CLEAR");
    return;
  }
  if (strcmp(av[0], "DUMP") == 0) {
    emit_ann(app, 0);
    return;
  }
  if (strcmp(av[0], "COMMIT") == 0) {
    if (!ann_complete(&app->ann)) {
      say_err(app, "points");
      return;
    }
    app->ann_id++;
    emit_ann(app, app->ann_id);
    return;
  }
  if (strcmp(av[0], "INFO") == 0) {
    snprintf(app->out, sizeof app->out, "$INFO,%lu,%d,%d,%d",
             (unsigned long)app->stats.area, (int)app->stats.elong10,
             (int)app->stats.tex10, (int)app->stats.reason);
    send_buf(app);
    return;
  }
  if (strcmp(av[0], "DETECT") == 0 || strcmp(av[0], "ONCE") == 0) {
    run_detect(app, app->mode == BROW_MODE_LINE || !app->frozen);
    return;
  }
  if (strcmp(av[0], "RUN") == 0) {
    app->mode = BROW_MODE_LINE;
    app->running = 1;
    say_ok(app, "RUN");
    return;
  }
  if (strcmp(av[0], "STOP") == 0) {
    app->running = 0;
    say_ok(app, "STOP");
    return;
  }
  if (strcmp(av[0], "SKIP") == 0) {
    if (argc != 2 || parse_int(av[1], &x) != 0 || x < 1 || x > 1000) {
      say_err(app, "skip");
      return;
    }
    app->frame_div = (uint16_t)x;
    say_ok(app, "SKIP");
    return;
  }
  if (strcmp(av[0], "THR") == 0) {
    if (argc != 2 || parse_int(av[1], &x) != 0 || x < 0 || x > 255) {
      say_err(app, "thr");
      return;
    }
    app->cfg.thresh = (uint8_t)x;
    say_ok(app, "THR");
    return;
  }
  if (strcmp(av[0], "TEX") == 0 || strcmp(av[0], "GRAD") == 0) {
    float v;
    if (argc != 2 || parse_float(av[1], &v) != 0 || v < 0.f || v > 255.f) {
      say_err(app, "tex");
      return;
    }
    app->cfg.front_tex_min = v;
    say_ok(app, "TEX");
    return;
  }
  if (strcmp(av[0], "POLAR") == 0) {
    if (argc != 2) {
      say_err(app, "polar");
      return;
    }
    upper_copy(av[1]);
    if (strcmp(av[1], "DARK") == 0) {
      app->cfg.polar = BROW_POLAR_DARK;
    } else if (strcmp(av[1], "LIGHT") == 0) {
      app->cfg.polar = BROW_POLAR_LIGHT;
    } else {
      say_err(app, "polar");
      return;
    }
    say_ok(app, "POLAR");
    return;
  }
  if (strcmp(av[0], "CC") == 0) {
    if (argc != 2 || (strcmp(av[1], "0") != 0 && strcmp(av[1], "1") != 0)) {
      say_err(app, "cc");
      return;
    }
    if (av[1][0] == '1' && (app->label == 0 || app->queue_cap < (uint32_t)app->w * app->h)) {
      say_err(app, "work");
      return;
    }
    app->use_cc = (uint8_t)(av[1][0] == '1');
    say_ok(app, "CC");
    return;
  }
  if (strcmp(av[0], "FLIP") == 0) {
    if (argc != 2 || (strcmp(av[1], "0") != 0 && strcmp(av[1], "1") != 0)) {
      say_err(app, "flip");
      return;
    }
    app->flip_when_front = (uint8_t)(av[1][0] == '1');
    say_ok(app, "FLIP");
    return;
  }
  if (strcmp(av[0], "CAL") == 0 || strcmp(av[0], "SETCAL") == 0) {
    float v[9];
    int i;
    if (argc != 10) {
      say_err(app, "cal");
      return;
    }
    for (i = 0; i < 9; i++) {
      if (parse_float(av[i + 1], &v[i]) != 0) {
        say_err(app, "cal");
        return;
      }
    }
    app->calib.ax = v[0];
    app->calib.bx = v[1];
    app->calib.cx = v[2];
    app->calib.ay = v[3];
    app->calib.by = v[4];
    app->calib.cy = v[5];
    app->calib.z_front_mm10 = v[6];
    app->calib.z_back_mm10 = v[7];
    app->calib.rz_offset_deg10 = v[8];
    say_ok(app, "CAL");
    return;
  }
  say_err(app, "cmd");
}

int brow_app_init(brow_app_t *app, const brow_port_t *port,
                  uint8_t *gray, uint16_t w, uint16_t h,
                  uint16_t *label, uint32_t *queue, uint32_t queue_cap)
{
  if (app == 0 || port == 0 || gray == 0 || w == 0 || h == 0 || w > 1024u || h > 1024u) {
    return -1;
  }
  memset(app, 0, sizeof *app);
  app->port = *port;
  app->gray = gray;
  app->label = label;
  app->queue = queue;
  app->queue_cap = queue_cap;
  app->w = w;
  app->h = h;
  app->use_cc = 1;
  app->flip_when_front = 1;
  app->frame_div = 1;
  app->cur_x = -1;
  app->cur_y = -1;
  app->mode = BROW_MODE_ANNOTATE;
  brow_detect_cfg_default(&app->cfg);
  brow_calib_default(&app->calib);
  ann_reset(&app->ann);
  if (app->use_cc && (label == 0 || queue == 0 || queue_cap < (uint32_t)w * h)) {
    return -1;
  }
  return 0;
}

void brow_app_banner(brow_app_t *app)
{
  snprintf(app->out, sizeof app->out, "$VER,%s", BROW_FW_VERSION);
  send_buf(app);
}

void brow_app_putc(brow_app_t *app, char ch)
{
  if (ch == '\r') {
    return;
  }
  if (app->overflow) {
    if (ch == '\n') {
      app->overflow = 0;
    }
    return;
  }
  if (ch == '\n') {
    app->line[app->line_n] = '\0';
    app->line_n = 0;
    handle_line(app, app->line);
    return;
  }
  if (app->line_n + 1u >= sizeof app->line) {
    app->line_n = 0;
    app->overflow = 1;
    say_err(app, "line");
    return;
  }
  app->line[app->line_n++] = ch;
}

void brow_app_poll(brow_app_t *app)
{
  if (app->port.read_byte == 0) {
    return;
  }
  for (;;) {
    int b = app->port.read_byte(app->port.user);
    if (b < 0) {
      break;
    }
    brow_app_putc(app, (char)b);
  }
}

void brow_app_on_frame(brow_app_t *app)
{
  if (app->mode != BROW_MODE_LINE || !app->running) {
    return;
  }
  app->frame_i++;
  if (app->frame_div == 0u) {
    app->frame_div = 1u;
  }
  if ((app->frame_i % app->frame_div) != 0u) {
    return;
  }
  app->frozen = 0;
  run_detect(app, 1);
}

int brow_app_line_running(const brow_app_t *app)
{
  return app->mode == BROW_MODE_LINE && app->running;
}
