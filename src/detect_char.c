#include "../include/detect_char.h"

/* See cut.h: the clean image and the exact boxes, for cut. */
#define CLEAN "to_cut_clean.png"
#define BOXES "to_cut_boxes.txt"

/*                                             pixel loading and pixel uses */

// Loads any PNG and converts it to RGBA32 (NULL on error)
SDL_Surface *loadimg(const char *path) {
  SDL_Surface *raw = IMG_Load(path); // image as stored in the file
  if (raw == NULL) {
    printf("IMG_Load: %s\n", IMG_GetError());
    return NULL;
  }
  SDL_Surface *img = SDL_ConvertSurfaceFormat(raw, SDL_PIXELFORMAT_RGBA32, 0);
  SDL_FreeSurface(raw);
  if (img == NULL)
    printf("SDL_ConvertSurfaceFormat: %s\n", SDL_GetError());
  return img;
}

// get pixel function. take SDL_Surface with coordonates and return the
// associated pixel
Uint32 getpix(const SDL_Surface *img, int x, int y) {
  const Uint8 *p = (const Uint8 *)img->pixels + y * img->pitch + x * 4;
  Uint32 val = 0; // pixel value
  memcpy(&val, p, 4);
  return val;
}

// Map of the image: 1 where the gray level is under thr, 0 otherwise
Uint8 *blackmap(const SDL_Surface *img, int thr) {
  int w = img->w;                                // width
  int h = img->h;                                // height
  Uint8 *blk = calloc((size_t)w * (size_t)h, 1); // black map

  if (blk == NULL)
    return NULL;
  for (int y = 0; y < h; y++) {
    for (int x = 0; x < w; x++) {
      Uint8 r; // red
      Uint8 g; // green
      Uint8 b; // blue
      SDL_GetRGB(getpix(img, x, y), img->format, &r, &g, &b);
      blk[y * w + x] = r < thr;
    }
  }
  return blk;
}

/*                                                       lines and columns */

// Longest horizontal run of black pixels in row y
int runrow(const Uint8 *blk, int w, int y) {
  int best = 0; // longest run so far
  int cur = 0;  // current run

  for (int x = 0; x < w; x++) {
    cur = blk[y * w + x] ? cur + 1 : 0;
    if (cur > best)
      best = cur;
  }
  return best;
}

// Longest vertical run of black pixels in column x
int runcol(const Uint8 *blk, int w, int h, int x) {
  int best = 0; // longest run so far
  int cur = 0;  // current run

  for (int y = 0; y < h; y++) {
    cur = blk[y * w + x] ? cur + 1 : 0;
    if (cur > best)
      best = cur;
  }
  return best;
}

// memory leaks parts
void freelines(struct line *lns) {
  while (lns != NULL) {
    struct line *nx = lns->next; // next
    free(lns);
    lns = nx;
  }
}

void freecols(struct col *cls) {
  while (cls != NULL) {
    struct col *nx = cls->next; // next
    free(cls);
    cls = nx;
  }
}

// Horizontal lines: if 80% line is covered by black it's probably a line
struct line *findlines(const Uint8 *blk, int w, int h) {
  struct line *head = NULL; // list head

  // Go backwards so that the list ends up sorted by ascending y
  for (int y = h - 1; y >= 0; y--) {
    if (runrow(blk, w, y) * 100 < w * 80)
      continue;
    struct line *nw = malloc(sizeof(struct line)); // new node
    if (nw == NULL) {
      printf("findlines: out of memory\n");
      freelines(head);
      return NULL;
    }
    nw->y = y;
    nw->next = head;
    head = nw;
  }
  return head;
}

// Vertical lines: same as horizontal but vertical
struct col *findcols(const Uint8 *blk, int w, int h) {
  struct col *head = NULL;

  for (int x = w - 1; x >= 0; x--) {
    if (runcol(blk, w, h, x) * 100 < h * 80)
      continue;
    struct col *nw = malloc(sizeof(struct col));
    if (nw == NULL) {
      printf("findcols: out of memory\n");
      freecols(head);
      return NULL;
    }
    nw->x = x;
    nw->next = head;
    head = nw;
  }
  return head;
}

// Removes the grid from the black map blk.
void cleargrid(Uint8 *blk, const SDL_Surface *img) {
  int w = img->w;                   // width
  int h = img->h;                   // height
  Uint8 *lmap = blackmap(img, 240); // everything that's not white
  if (lmap == NULL) {
    printf("cleargrid: out of memory\n");
    return;
  }
  struct line *lns = findlines(lmap, w, h); // horizontal lines
  struct col *cls = findcols(lmap, w, h);   // vertical lines
  free(lmap);

  for (const struct line *l = lns; l != NULL; l = l->next)
    for (int x = 0; x < w; x++)
      blk[l->y * w + x] = 0;
  for (const struct col *c = cls; c != NULL; c = c->next)
    for (int y = 0; y < h; y++)
      blk[y * w + c->x] = 0;
  freelines(lns);
  freecols(cls);
}

/*                                              Colors and drawing */

// nextcolor: calculate next color
void nextcolor(struct rect *rc, int n) {
  const int sr = 37;    // red step (randomly choose)
  const int sg = 91;    // green step (random)
  const int sb = 53;    // blue step (random)
  const int cmin = 40;  // lowest value of a channel (a frame is never black)
  const int cmod = 160; // number of values a channel can take

  rc->r = cmin + ((n + 1) * sr) % cmod;
  rc->g = cmin + ((n + 1) * sg) % cmod;
  rc->b = cmin + ((n + 1) * sb) % cmod;
  /* cut() ignores grey pixels: a frame must never have r == g == b */
  if (rc->r == rc->g && rc->g == rc->b)
    rc->b++;
}

// Draws the frame of rc with the renderer
void drawrect(SDL_Renderer *rdr, const struct rect *rc) {
  const int pad = 3; // gap between a character and its frame
  const int thk = 2; // thickness of a frame
  SDL_Rect out = {   // outer rectangle of the frame
                  rc->x1 - pad, rc->y1 - pad, rc->x2 - rc->x1 + 1 + 2 * pad,
                  rc->y2 - rc->y1 + 1 + 2 * pad};

  SDL_SetRenderDrawColor(rdr, rc->r, rc->g, rc->b, SDL_ALPHA_OPAQUE);
  for (int t = 0; t < thk; t++) {
    SDL_Rect in = {out.x + t, out.y + t, out.w - 2 * t, out.h - 2 * t};
    SDL_RenderDrawRect(rdr, &in);
  }
}
/*                                                Blocks of pixels */

// Flood fill (8 neighbours) from (sx, sy). Clears the visited pixels and
// stores the bounding box of the blob in rc. stk is a scratch stack of w*h
// ints.
void flood(Uint8 *blk, int w, int h, int *stk, int sx, int sy,
           struct rect *rc) {
  int top = 0; // stack size

  rc->x1 = sx;
  rc->y1 = sy;
  rc->x2 = sx;
  rc->y2 = sy;
  blk[sy * w + sx] = 0;
  stk[top++] = sy * w + sx;
  while (top > 0) {
    int p = stk[--top]; // current pixel index
    int px = p % w;     // current x
    int py = p / w;     // current y

    if (px < rc->x1)
      rc->x1 = px;
    if (px > rc->x2)
      rc->x2 = px;
    if (py < rc->y1)
      rc->y1 = py;
    if (py > rc->y2)
      rc->y2 = py;
    for (int dy = -1; dy <= 1; dy++) {
      for (int dx = -1; dx <= 1; dx++) {
        int nx = px + dx; // neighbour x
        int ny = py + dy; // neighbour y
        if (nx < 0 || ny < 0 || nx >= w || ny >= h)
          continue;
        if (blk[ny * w + nx]) {
          blk[ny * w + nx] = 0;
          stk[top++] = ny * w + nx;
        }
      }
    }
  }
}

// Frames every blob of pixels. Returns their number, -1 on error.
/*                                                  word list: stuck letters */

// Compares two boxes by their left side (for qsort)
int cmpx(const void *a, const void *b) {
  const struct rect *ra = a; // first box
  const struct rect *rb = b; // second box
  return ra->x1 - rb->x1;
}

// Compares two ints (for qsort)
int cmpint(const void *a, const void *b) {
  return *(const int *)a - *(const int *)b;
}

// Merges the boxes sharing most of their columns (pieces of a broken letter).
// The boxes must be sorted by x1. Returns the new number of boxes.
int merge(struct rect *bx, int n) {
  int m = 0; // number of boxes kept

  for (int i = 0; i < n; i++) {
    struct rect *last = m > 0 ? &bx[m - 1] : NULL; // previous box
    if (last != NULL) {
      int end = last->x2 < bx[i].x2 ? last->x2 : bx[i].x2;
      int ov = end - bx[i].x1 + 1;      // shared columns
      int wa = last->x2 - last->x1 + 1; // width of the previous box
      int wb = bx[i].x2 - bx[i].x1 + 1; // width of this box
      int small = wa < wb ? wa : wb;    // narrowest of the two
      if (ov * 2 > small) {
        if (bx[i].x2 > last->x2)
          last->x2 = bx[i].x2;
        if (bx[i].y1 < last->y1)
          last->y1 = bx[i].y1;
        if (bx[i].y2 > last->y2)
          last->y2 = bx[i].y2;
        continue;
      }
    }
    bx[m++] = bx[i];
  }
  return m;
}

// Median height of the boxes (height of a letter), -1 on error
int medheight(const struct rect *bx, int n) {
  int *hs = malloc((size_t)n * sizeof(int)); // heights

  if (hs == NULL)
    return -1;
  for (int i = 0; i < n; i++)
    hs[i] = bx[i].y2 - bx[i].y1 + 1;
  qsort(hs, (size_t)n, sizeof(int), cmpint);
  int med = hs[n / 2]; // median
  free(hs);
  return med;
}

// Shrinks the box rc to the black pixels it holds
void shrink(const Uint8 *blk, int w, struct rect *rc) {
  struct rect r = {rc->x2, rc->y2, rc->x1, rc->y1, 0, 0, 0}; // result

  for (int y = rc->y1; y <= rc->y2; y++) {
    for (int x = rc->x1; x <= rc->x2; x++) {
      if (!blk[y * w + x])
        continue;
      r.x1 = x < r.x1 ? x : r.x1;
      r.y1 = y < r.y1 ? y : r.y1;
      r.x2 = x > r.x2 ? x : r.x2;
      r.y2 = y > r.y2 ? y : r.y2;
    }
  }
  if (r.x1 <= r.x2)
    *rc = r;
}

// Column where rc is the easiest to cut: fewest black pixels, then closest
// to the middle. mg is the number of columns forbidden on each side.
int cutcol(const Uint8 *blk, int w, const struct rect *rc, int mg) {
  int best = -1; // best column
  int bink = 0;  // black pixels in the best column
  int bdist = 0; // distance of the best column to the middle

  for (int x = rc->x1 + mg; x <= rc->x2 - mg; x++) {
    int ink = 0; // black pixels in column x
    for (int y = rc->y1; y <= rc->y2; y++)
      ink += blk[y * w + x];
    int dist = abs(2 * x - rc->x1 - rc->x2); // distance to the middle
    if (best < 0 || ink < bink || (ink == bink && dist < bdist)) {
      best = x;
      bink = ink;
      bdist = dist;
    }
  }
  return best;
}

// Writes rc into out, cut in several boxes if it is too wide for a letter of
// height ht. Returns the new number of boxes in out.
int split(const Uint8 *blk, int w, struct rect rc, int ht, struct rect *out,
          int n) {
  int mg = ht * MARGIN / 100; // forbidden columns on each side
  if (mg < 2)
    mg = 2;
  if ((rc.x2 - rc.x1 + 1) * 100 > ht * SPLIT) {
    int x = cutcol(blk, w, &rc, mg); // where to cut
    if (x >= 0) {
      struct rect left = rc;  // part before the cut
      struct rect right = rc; // part from the cut
      left.x2 = x - 1;
      right.x1 = x;
      shrink(blk, w, &left);
      shrink(blk, w, &right);
      n = split(blk, w, left, ht, out, n);
      return split(blk, w, right, ht, out, n);
    }
  }
  out[n] = rc;
  return n + 1;
}

// Turns the blobs of a word into letters, from left to right, in out.
// out needs one box per column of the image. Returns their number, -1 on error.
int letters(const Uint8 *blk, int w, struct rect *bx, int n, struct rect *out) {
  int m = 0; // number of letters

  if (n == 0)
    return 0;
  qsort(bx, (size_t)n, sizeof(struct rect), cmpx);
  n = merge(bx, n);
  int ht = medheight(bx, n); // height of a letter
  if (ht < 0)
    return -1;
  for (int i = 0; i < n; i++) {
    /* specks much smaller than a letter are noise */
    if ((bx[i].y2 - bx[i].y1 + 1) * 2 < ht)
      continue;
    m = split(blk, w, bx[i], ht, out, m);
  }
  return m;
}

// Frames every character. grid = 0: the image is one word of the list.
// Returns the number of characters, -1 on error.
int scan(SDL_Renderer *rdr, SDL_Surface *img, Uint8 *blk, int grid) {
  int w = img->w;                                       // width
  int h = img->h;                                       // height
  size_t size = (size_t)w * (size_t)h;                  // number of pixels
  int n = 0;                                            // number of blobs found
  int ret = -1;                                         // result
  int *stk = malloc(size * sizeof(int));                // stack
  Uint8 *copy = malloc(size);                           // flood erases blk
  struct rect *bx = malloc(size * sizeof(struct rect)); // blobs
  struct rect *out = malloc(size * sizeof(struct rect)); // letters
  FILE *boxes = fopen(BOXES, "w"); // exact box of every character

  if (stk != NULL && copy != NULL && bx != NULL && out != NULL &&
      boxes != NULL) {
    memcpy(copy, blk, size);
    for (int y = 0; y < h; y++)
      for (int x = 0; x < w; x++)
        if (blk[y * w + x])
          flood(blk, w, h, stk, x, y, &bx[n++]);

    struct rect *res = bx; // boxes to draw
    if (!grid) {
      n = letters(copy, w, bx, n, out);
      res = out;
    }
    for (int i = 0; i < n; i++) {
      fprintf(boxes, "%d %d %d %d\n", res[i].x1, res[i].y1, res[i].x2,
              res[i].y2);
      nextcolor(&res[i], i);
      drawrect(rdr, &res[i]);
    }
    ret = n;
  }
  free(stk);
  free(copy);
  free(bx);
  free(out);
  if (boxes != NULL && fclose(boxes) != 0)
    ret = -1;
  return ret;
}
//                                   begin program

// Does the work once the image is loaded. Returns 0 on success, 1 on error.
int work(SDL_Surface *img, int grid) {
  int ret = 1;                                         // exit code
  Uint8 *blk = blackmap(img, 128);                     // black map
  SDL_Renderer *rdr = SDL_CreateSoftwareRenderer(img); // draws on img

  if (blk == NULL)
    printf("blackmap: out of memory\n");
  else if (rdr == NULL)
    printf("SDL_CreateSoftwareRenderer: %s\n", SDL_GetError());
  else {
    if (grid)
      cleargrid(blk, img);
    /* the frames are drawn on img: keep a clean copy for cut */
    if (IMG_SavePNG(img, CLEAN) != 0)
      printf("IMG_SavePNG: %s\n", IMG_GetError());
    else if (scan(rdr, img, blk, grid) < 0)
      printf("scan: out of memory\n");
    else if (IMG_SavePNG(img, "to_cut.png") != 0)
      printf("IMG_SavePNG: %s\n", IMG_GetError());
    else
      ret = 0;
  }
  if (rdr != NULL)
    SDL_DestroyRenderer(rdr);
  free(blk);
  return ret;
}

// main function called by main.c

int detect_char(const char *path) {
  const char *base = strrchr(path, '/'); // file name without directories
  base = base != NULL ? base + 1 : path;
  int grid = strncmp(base, "grid", 4) == 0; // 1: grid, 0: word
  if (!grid && strncmp(base, "word", 4) != 0) {
    printf("expected grid.png or word<n>.png, got %s\n", base);
    return 1;
  }
  if ((IMG_Init(IMG_INIT_PNG) & IMG_INIT_PNG) == 0) {
    printf("IMG_Init: %s\n", IMG_GetError());
    return 1;
  }

  int ret = 1; // exit code
  SDL_Surface *img = loadimg(path);
  if (img != NULL) {
    ret = work(img, grid);
    SDL_FreeSurface(img);
  }
  IMG_Quit();
  return ret;
}

int main(int argc, char **argv) {
  if (argc < 2) {
    fprintf(stderr, "usage: %s image\n", argv[0]);
    return 1;
  }
  return detect_char(argv[1]) == 0 ? 0 : 1;
}
