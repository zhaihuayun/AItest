#include "brow_detect.h"

#include <math.h>
#include <string.h>

void brow_detect_cfg_default(brow_detect_cfg_t *cfg)
{
  cfg->thresh = 100;
  cfg->polar = BROW_POLAR_DARK;
  cfg->min_area = 80;
  cfg->min_elong = 2.0f;
  cfg->front_tex_min = 8.0f;
  cfg->min_conf = 35;
}

static int is_fg(uint8_t g, const brow_detect_cfg_t *cfg)
{
  if (cfg->polar == BROW_POLAR_LIGHT) {
    return g > cfg->thresh;
  }
  return g < cfg->thresh;
}

static uint16_t image_stride(const brow_image_t *img)
{
  return img->stride == 0 ? img->w : img->stride;
}

static void clear_pose(brow_pose_t *pose)
{
  memset(pose, 0, sizeof *pose);
  pose->side = BROW_SIDE_NONE;
}

static void fill_stats(brow_stats_t *stats, uint32_t area, float elong, float tex, int reason)
{
  if (elong > 3200.f) {
    elong = 3200.f;
  }
  if (elong < 0.f) {
    elong = 0.f;
  }
  if (tex < 0.f) {
    tex = 0.f;
  }
  stats->area = area;
  stats->elong10 = (int16_t)lroundf(elong * 10.f);
  stats->tex10 = (int16_t)lroundf(tex * 10.f);
  stats->reason = (int16_t)reason;
}

static int largest_blob(const brow_image_t *img, const brow_detect_cfg_t *cfg,
                        const brow_work_t *work, uint16_t *best_id, uint32_t *best_area)
{
  uint16_t stride = image_stride(img);
  uint32_t npx = (uint32_t)img->w * (uint32_t)img->h;
  uint16_t next = 1;
  uint32_t i;

  *best_id = 0;
  *best_area = 0;
  memset(work->label, 0, npx * sizeof(uint16_t));

  for (i = 0; i < npx; i++) {
    uint16_t x = (uint16_t)(i % img->w);
    uint16_t y = (uint16_t)(i / img->w);
    uint32_t qh = 0;
    uint32_t qt = 0;
    uint32_t count = 0;
    static const int dx[4] = {1, -1, 0, 0};
    static const int dy[4] = {0, 0, 1, -1};

    if (work->label[i] != 0) {
      continue;
    }
    if (!is_fg(img->gray[(uint32_t)y * stride + x], cfg)) {
      continue;
    }
    if (qt >= work->queue_cap) {
      return -1;
    }
    work->queue[qt++] = i;
    work->label[i] = next;
    count = 1;
    while (qh < qt) {
      uint32_t p = work->queue[qh++];
      uint16_t px = (uint16_t)(p % img->w);
      uint16_t py = (uint16_t)(p / img->w);
      int k;
      for (k = 0; k < 4; k++) {
        int nx = (int)px + dx[k];
        int ny = (int)py + dy[k];
        uint32_t ni;
        if (nx < 0 || ny < 0 || nx >= (int)img->w || ny >= (int)img->h) {
          continue;
        }
        ni = (uint32_t)ny * img->w + (uint32_t)nx;
        if (work->label[ni] != 0) {
          continue;
        }
        if (!is_fg(img->gray[(uint32_t)ny * stride + (uint32_t)nx], cfg)) {
          continue;
        }
        if (qt >= work->queue_cap) {
          return -1;
        }
        work->label[ni] = next;
        work->queue[qt++] = ni;
        count++;
      }
    }
    if (count > *best_area) {
      *best_area = count;
      *best_id = next;
    }
    if (next == 65535u) {
      break;
    }
    next++;
  }
  return 0;
}

int brow_detect_gray(const brow_image_t *img, const brow_detect_cfg_t *cfg,
                     const brow_work_t *work, brow_pose_t *pose, brow_stats_t *stats)
{
  uint16_t stride;
  uint16_t blob = 0;
  int use_cc;
  uint32_t area_hint = 0;
  uint32_t n = 0;
  int64_t sumx = 0, sumy = 0, sumxx = 0, sumyy = 0, sumxy = 0;
  int64_t sumg = 0, sumg2 = 0;
  float cx, cy, cxx, cyy, cxy, tr, det, disc, l1, l2, elong, tex, mean, var;
  float ang, cs, sn, tmin = 0.f, tmax = 0.f, span;
  int have_t = 0;
  int minx = 0, miny = 0, maxx = 0, maxy = 0;
  int hx, hy, tx, ty;
  uint32_t bins[8];
  uint32_t c_lo, c_hi;
  float best_abs = -1.f;
  int archx = 0, archy = 0;
  float vx, vy, len;
  float conf;
  uint16_t y;
  brow_stats_t local;

  if (stats == 0) {
    stats = &local;
  }
  memset(stats, 0, sizeof *stats);
  if (img == 0 || cfg == 0 || pose == 0 || img->gray == 0 || img->w == 0 || img->h == 0) {
    return -1;
  }
  stride = image_stride(img);
  if (stride < img->w) {
    return -1;
  }
  clear_pose(pose);
  use_cc = (work != 0 && work->label != 0);
  if (use_cc) {
    uint32_t need = (uint32_t)img->w * (uint32_t)img->h;
    if (work->queue == 0 || work->queue_cap < need) {
      fill_stats(stats, 0, 0.f, 0.f, BROW_REJECT_WORK);
      return -1;
    }
    if (largest_blob(img, cfg, work, &blob, &area_hint) != 0) {
      fill_stats(stats, 0, 0.f, 0.f, BROW_REJECT_WORK);
      return -1;
    }
    if (blob == 0) {
      fill_stats(stats, 0, 0.f, 0.f, BROW_REJECT_EMPTY);
      return 0;
    }
  }

  for (y = 0; y < img->h; y++) {
    uint16_t x;
    for (x = 0; x < img->w; x++) {
      uint32_t li = (uint32_t)y * img->w + x;
      uint8_t g = img->gray[(uint32_t)y * stride + x];
      if (use_cc) {
        if (work->label[li] != blob) {
          continue;
        }
      } else if (!is_fg(g, cfg)) {
        continue;
      }
      sumx += x;
      sumy += y;
      sumxx += (int64_t)x * x;
      sumyy += (int64_t)y * y;
      sumxy += (int64_t)x * y;
      sumg += g;
      sumg2 += (int64_t)g * g;
      n++;
    }
  }
  if (n == 0) {
    fill_stats(stats, 0, 0.f, 0.f, BROW_REJECT_EMPTY);
    return 0;
  }
  if (n < cfg->min_area) {
    fill_stats(stats, n, 0.f, 0.f, BROW_REJECT_AREA);
    return 0;
  }

  cx = (float)sumx / (float)n;
  cy = (float)sumy / (float)n;
  cxx = (float)sumxx / (float)n - cx * cx;
  cyy = (float)sumyy / (float)n - cy * cy;
  cxy = (float)sumxy / (float)n - cx * cy;
  if (cxx < 0.f) {
    cxx = 0.f;
  }
  if (cyy < 0.f) {
    cyy = 0.f;
  }
  mean = (float)sumg / (float)n;
  var = (float)sumg2 / (float)n - mean * mean;
  if (var < 0.f) {
    var = 0.f;
  }
  tex = sqrtf(var);
  tr = cxx + cyy;
  det = cxx * cyy - cxy * cxy;
  disc = tr * tr * 0.25f - det;
  if (disc < 0.f) {
    disc = 0.f;
  }
  l1 = tr * 0.5f + sqrtf(disc);
  l2 = tr * 0.5f - sqrtf(disc);
  if (l2 < 0.25f) {
    l2 = 0.25f;
  }
  elong = l1 / l2;
  if (elong < cfg->min_elong) {
    fill_stats(stats, n, elong, tex, BROW_REJECT_SHAPE);
    return 0;
  }

  ang = 0.5f * atan2f(2.f * cxy, cxx - cyy);
  cs = cosf(ang);
  sn = sinf(ang);
  for (y = 0; y < img->h; y++) {
    uint16_t x;
    for (x = 0; x < img->w; x++) {
      uint32_t li = (uint32_t)y * img->w + x;
      float t;
      if (use_cc) {
        if (work->label[li] != blob) {
          continue;
        }
      } else if (!is_fg(img->gray[(uint32_t)y * stride + x], cfg)) {
        continue;
      }
      t = ((float)x - cx) * cs + ((float)y - cy) * sn;
      if (!have_t || t < tmin) {
        tmin = t;
        minx = (int)x;
        miny = (int)y;
      }
      if (!have_t || t > tmax) {
        tmax = t;
        maxx = (int)x;
        maxy = (int)y;
      }
      have_t = 1;
    }
  }
  span = tmax - tmin;
  if (!have_t || span < 1.f) {
    fill_stats(stats, n, elong, tex, BROW_REJECT_SHAPE);
    return 0;
  }
  memset(bins, 0, sizeof bins);
  for (y = 0; y < img->h; y++) {
    uint16_t x;
    for (x = 0; x < img->w; x++) {
      uint32_t li = (uint32_t)y * img->w + x;
      float t;
      int bin;
      if (use_cc) {
        if (work->label[li] != blob) {
          continue;
        }
      } else if (!is_fg(img->gray[(uint32_t)y * stride + x], cfg)) {
        continue;
      }
      t = ((float)x - cx) * cs + ((float)y - cy) * sn;
      bin = (int)(((t - tmin) / span) * 8.f);
      if (bin < 0) {
        bin = 0;
      }
      if (bin > 7) {
        bin = 7;
      }
      bins[bin]++;
    }
  }
  c_lo = bins[0] + bins[1];
  c_hi = bins[6] + bins[7];
  if (c_lo >= c_hi) {
    hx = minx;
    hy = miny;
    tx = maxx;
    ty = maxy;
  } else {
    hx = maxx;
    hy = maxy;
    tx = minx;
    ty = miny;
  }

  vx = (float)(tx - hx);
  vy = (float)(ty - hy);
  len = sqrtf(vx * vx + vy * vy);
  if (len < 1.f) {
    fill_stats(stats, n, elong, tex, BROW_REJECT_SHAPE);
    return 0;
  }
  for (y = 0; y < img->h; y++) {
    uint16_t x;
    for (x = 0; x < img->w; x++) {
      uint32_t li = (uint32_t)y * img->w + x;
      float cross, dist, ad;
      if (use_cc) {
        if (work->label[li] != blob) {
          continue;
        }
      } else if (!is_fg(img->gray[(uint32_t)y * stride + x], cfg)) {
        continue;
      }
      cross = vx * ((float)y - (float)hy) - vy * ((float)x - (float)hx);
      dist = cross / len;
      ad = dist < 0.f ? -dist : dist;
      if (ad > best_abs) {
        best_abs = ad;
        archx = (int)x;
        archy = (int)y;
      }
    }
  }
  if (best_abs < 1.5f) {
    float mx = 0.5f * (float)(hx + tx);
    float my = 0.5f * (float)(hy + ty);
    float best_d = 1.0e30f;
    for (y = 0; y < img->h; y++) {
      uint16_t x;
      for (x = 0; x < img->w; x++) {
        uint32_t li = (uint32_t)y * img->w + x;
        float dx, dy, d2;
        if (use_cc) {
          if (work->label[li] != blob) {
            continue;
          }
        } else if (!is_fg(img->gray[(uint32_t)y * stride + x], cfg)) {
          continue;
        }
        dx = (float)x - mx;
        dy = (float)y - my;
        d2 = dx * dx + dy * dy;
        if (d2 < best_d) {
          best_d = d2;
          archx = (int)x;
          archy = (int)y;
        }
      }
    }
  }

  pose->side = (tex >= cfg->front_tex_min) ? BROW_SIDE_FRONT : BROW_SIDE_BACK;
  conf = 45.f;
  if (elong >= 4.f) {
    conf += 20.f;
  } else if (elong >= 2.5f) {
    conf += 10.f;
  }
  if (fabsf(tex - cfg->front_tex_min) >= 8.f) {
    conf += 15.f;
  }
  if (n >= 400u) {
    conf += 10.f;
  }
  if (conf > 99.f) {
    conf = 99.f;
  }
  pose->confidence = (uint8_t)lroundf(conf);
  if (pose->confidence < cfg->min_conf) {
    clear_pose(pose);
    fill_stats(stats, n, elong, tex, BROW_REJECT_CONF);
    return 0;
  }

  pose->found = 1;
  pose->cx = (int16_t)lroundf(cx);
  pose->cy = (int16_t)lroundf(cy);
  pose->head.x = (int16_t)hx;
  pose->head.y = (int16_t)hy;
  pose->tail.x = (int16_t)tx;
  pose->tail.y = (int16_t)ty;
  pose->arch.x = (int16_t)archx;
  pose->arch.y = (int16_t)archy;
  pose->ang_deg10 = (int16_t)lroundf(atan2f((float)(ty - hy), (float)(tx - hx)) * 57.2957795f * 10.f);
  pose->area = n;
  fill_stats(stats, n, elong, tex, BROW_OK);
  return 0;
}

int brow_detect_selftest(void)
{
  enum { W = 64, H = 32 };
  static uint8_t gray[W * H];
  static uint16_t label[W * H];
  static uint32_t queue[W * H];
  brow_image_t img;
  brow_detect_cfg_t cfg;
  brow_work_t work;
  brow_pose_t pose;
  brow_stats_t stats;
  int x, y;
  int xmin, xmax;

  memset(gray, 200, sizeof gray);
  for (y = 13; y <= 18; y++) {
    for (x = 8; x <= 55; x++) {
      gray[y * W + x] = 30;
    }
  }
  img.gray = gray;
  img.w = W;
  img.h = H;
  img.stride = W;
  brow_detect_cfg_default(&cfg);
  work.label = label;
  work.queue = queue;
  work.queue_cap = W * H;
  if (brow_detect_gray(&img, &cfg, &work, &pose, &stats) != 0) {
    return -1;
  }
  if (!pose.found || pose.side != BROW_SIDE_BACK || stats.reason != BROW_OK) {
    return -1;
  }
  if (stats.tex10 > 5) {
    return -1;
  }
  xmin = pose.head.x < pose.tail.x ? pose.head.x : pose.tail.x;
  xmax = pose.head.x > pose.tail.x ? pose.head.x : pose.tail.x;
  if (xmin > 14 || xmax < 48) {
    return -1;
  }
  if (pose.cx < 28 || pose.cx > 36 || pose.cy < 13 || pose.cy > 18) {
    return -1;
  }
  return 0;
}
