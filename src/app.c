
#define _POSIX_C_SOURCE 200809L

#include "../include/app.h"
#include "../include/dataset.h"
#include "../include/demos_ui.h"
#include "../include/grid.h"
#include "../include/gridgen_ui.h"
#include "../include/letter_prep.h"
#include "../include/nn.h"
#include "../include/preprocessing.h"
#include "../include/solver.h"
#include "../include/split.h"

#include <SDL2/SDL_image.h>
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define PREVIEW_MAX 800 /* longest side of the live-rotated preview, in px */
#define TEMP_WORK_DIR "/tmp/ocr_gui_work"
#define WEIGHTS_PATH "weights.bin"
#define MAX_GRID_DIM 256
#define MAX_WORDS 256
#define MAX_WORD_LEN 128
#define TRAIN_EPOCHS 15
#define TRAIN_HIDDEN 128
#define TRAIN_RATE 0.05
#define TRAIN_SEED 1u

/* Declared like in ocr.c because detect_char.h and cut.h conflict. */
int detect_char(const char *path);
int cut(void);

typedef struct {
  int x0;
  int y0;
  int x1;
  int y1;
  int found;
  char word[MAX_WORD_LEN];
} SolvedWord;

/* ---------- image pane (drawing area scaled to fit) ---------- */

static gboolean on_draw_pane(GtkWidget *widget, cairo_t *cr,
                             gpointer user_data) {
  ImagePane *pane = (ImagePane *)user_data;
  int width = gtk_widget_get_allocated_width(widget);
  int height = gtk_widget_get_allocated_height(widget);

  if (pane->pixbuf) {
    int iw = gdk_pixbuf_get_width(pane->pixbuf);
    int ih = gdk_pixbuf_get_height(pane->pixbuf);
    double scale = MIN((double)width / iw, (double)height / ih);

    cairo_translate(cr, (width - iw * scale) / 2, (height - ih * scale) / 2);
    cairo_scale(cr, scale, scale);
    gdk_cairo_set_source_pixbuf(cr, pane->pixbuf, 0, 0);
    cairo_pattern_set_filter(cairo_get_source(cr), CAIRO_FILTER_BILINEAR);
    cairo_paint(cr);
  } else if (pane->placeholder) {
    cairo_text_extents_t ext;

    cairo_set_source_rgb(cr, 0.5, 0.5, 0.5);
    cairo_set_font_size(cr, 14);
    cairo_text_extents(cr, pane->placeholder, &ext);
    cairo_move_to(cr, (width - ext.width) / 2 - ext.x_bearing,
                  (height - ext.height) / 2 - ext.y_bearing);
    cairo_show_text(cr, pane->placeholder);
  }
  return FALSE;
}

static void pane_init(ImagePane *pane, const char *placeholder) {
  pane->pixbuf = NULL;
  pane->placeholder = placeholder;
  pane->area = gtk_drawing_area_new();
  gtk_widget_set_size_request(pane->area, 200, 200);
  g_signal_connect(pane->area, "draw", G_CALLBACK(on_draw_pane), pane);
}

/* Takes ownership of pixbuf (may be NULL to go back to the placeholder). */
static void pane_set_pixbuf(ImagePane *pane, GdkPixbuf *pixbuf) {
  if (pane->pixbuf)
    g_object_unref(pane->pixbuf);
  pane->pixbuf = pixbuf;
  gtk_widget_queue_draw(pane->area);
}

/* ---------- SDL <-> GdkPixbuf ---------- */

static void free_surface(guchar *pixels __attribute__((unused)),
                         gpointer surface) {
  SDL_FreeSurface((SDL_Surface *)surface);
}

static GdkPixbuf *surface_to_pixbuf(SDL_Surface *surface) {
  return gdk_pixbuf_new_from_data((guchar *)surface->pixels, GDK_COLORSPACE_RGB,
                                  TRUE, 8, surface->w, surface->h,
                                  surface->pitch, free_surface, surface);
}

static SDL_Surface *make_preview(SDL_Surface *src, int max_side) {
  SDL_Surface *rgba = SDL_ConvertSurfaceFormat(src, SDL_PIXELFORMAT_RGBA32, 0);
  if (!rgba)
    return NULL;

  int longest = rgba->w > rgba->h ? rgba->w : rgba->h;
  if (longest <= max_side)
    return rgba;

  double ratio = (double)max_side / longest;
  int nw = (int)(rgba->w * ratio);
  int nh = (int)(rgba->h * ratio);
  SDL_Surface *small = SDL_CreateRGBSurfaceWithFormat(
      0, nw > 0 ? nw : 1, nh > 0 ? nh : 1, 32, SDL_PIXELFORMAT_RGBA32);
  if (small) {
    SDL_SetSurfaceBlendMode(rgba, SDL_BLENDMODE_NONE);
    SDL_BlitScaled(rgba, NULL, small, NULL);
  }
  SDL_FreeSurface(rgba);
  return small;
}

static void update_rotation(AppState *state) {
  if (!state->preview)
    return;

  double angle = gtk_range_get_value(GTK_RANGE(state->rotation_slider));
  SDL_Surface *rotated = preprocess_rotate(state->preview, angle);

  if (rotated)
    pane_set_pixbuf(&state->before, surface_to_pixbuf(rotated));
}

static void on_rotation_changed(GtkRange *range __attribute__((unused)),
                                gpointer user_data) {
  update_rotation((AppState *)user_data);
}

static void on_reset_clicked(GtkWidget *button __attribute__((unused)),
                             gpointer user_data) {
  AppState *state = (AppState *)user_data;

  gtk_range_set_value(GTK_RANGE(state->rotation_slider), 0);
}

static void on_auto_clicked(GtkWidget *button __attribute__((unused)),
                            gpointer user_data) {
  AppState *state = (AppState *)user_data;
  double angle;

  if (!state->original)
    return;
  if (preprocess_find_angle(state->original, &angle) != 0) {
    g_print("Automatic rotation failed\n");
    return;
  }
  gtk_range_set_value(GTK_RANGE(state->rotation_slider), angle);
}

static void show_error(AppState *state, const char *message) {
  GtkWidget *dialog = gtk_message_dialog_new(
      GTK_WINDOW(state->window), GTK_DIALOG_MODAL, GTK_MESSAGE_ERROR,
      GTK_BUTTONS_CLOSE, "%s", message);

  gtk_dialog_run(GTK_DIALOG(dialog));
  gtk_widget_destroy(dialog);
}

static int ensure_dir(const char *path) {
  if (mkdir(path, 0755) != 0 && errno != EEXIST)
    return -1;
  return 0;
}

static int has_png_ext(const char *name) {
  size_t len = strlen(name);
  return len > 4 && strcmp(name + len - 4, ".png") == 0;
}

static void clear_dir_pngs(const char *dir) {
  char full[512];
  DIR *d = opendir(dir);

  if (!d)
    return;
  for (struct dirent *e = readdir(d); e; e = readdir(d)) {
    if (!has_png_ext(e->d_name))
      continue;
    snprintf(full, sizeof(full), "%s/%s", dir, e->d_name);
    remove(full);
  }
  closedir(d);
}

static char class_to_char(int idx, int n_out) {
  if (idx >= 0 && idx < 26 && n_out >= 26)
    return (char)('A' + idx);
  return '?';
}

static char predict_letter_file(const Net *net, const char *path) {
  double vec[LETTER_PIXELS];
  int pred;

  if (!net)
    return '?';
  if (letter_load(path, vec) != 0)
    return '?';
  pred = nn_predict((Net *)net, vec);
  return class_to_char(pred, net->n_out);
}

/* Runs detect_char + cut inside work_dir and reads positions.txt. */
static int run_cut_in_dir(const char *work_dir, const char *img_name,
                          const SDL_Surface *piece, int *lines_out,
                          int *cols_out, int *line_ids, int max_letters) {
  char full_path[512];
  char pos_path[512];
  SDL_Surface *bw = preprocess_clean(piece);
  int origin = open(".", O_RDONLY);
  int n_letters = 0;

  if (bw && strncmp(img_name, "word", 4) == 0) {
    SDL_Surface *prepared = preprocess_prepare_word(bw);
    SDL_FreeSurface(bw);
    bw = prepared;
  }
  if (!bw || origin < 0) {
    if (bw)
      SDL_FreeSurface(bw);
    if (origin >= 0)
      close(origin);
    return -1;
  }
  if (ensure_dir(work_dir) != 0) {
    SDL_FreeSurface(bw);
    close(origin);
    return -1;
  }
  snprintf(full_path, sizeof(full_path), "%s/%s", work_dir, img_name);
  if (IMG_SavePNG(bw, full_path) != 0) {
    SDL_FreeSurface(bw);
    close(origin);
    return -1;
  }
  SDL_FreeSurface(bw);

  if (chdir(work_dir) != 0) {
    close(origin);
    return -1;
  }
  clear_dir_pngs("letter");
  if (detect_char(img_name) != 0 || cut() != 0) {
    if (fchdir(origin) != 0)
      g_print("Warning: fchdir failed\n");
    close(origin);
    return -1;
  }
  if (fchdir(origin) != 0) {
    close(origin);
    return -1;
  }
  close(origin);

  snprintf(pos_path, sizeof(pos_path), "%s/letter/positions.txt", work_dir);
  FILE *fp = fopen(pos_path, "r");
  if (!fp)
    return -1;

  int line_idx = 0;
  int max_line = -1;
  int per_line[MAX_GRID_DIM] = {0};
  while (n_letters < max_letters &&
         fscanf(fp, "%*d %d %*d %*d %*d %*d", &line_idx) == 1) {
    if (line_idx >= 0 && line_idx < MAX_GRID_DIM) {
      if (line_ids)
        line_ids[n_letters] = line_idx;
      per_line[line_idx]++;
      if (line_idx > max_line)
        max_line = line_idx;
      n_letters++;
    }
  }
  fclose(fp);

  *lines_out = max_line >= 0 ? max_line + 1 : 0;
  *cols_out = 0;
  for (int r = 0; r <= max_line; r++)
    if (per_line[r] > *cols_out)
      *cols_out = per_line[r];
  return n_letters;
}

/* Reconstructs Grid from cut letters in work_dir/letter/. */
static Grid *reconstruct_grid(const Net *net, const SDL_Surface *grid_img) {
  const char *dir = TEMP_WORK_DIR "/grid";
  int line_ids[MAX_GRID_DIM * MAX_GRID_DIM];
  int lines = 0;
  int cols = 0;
  int total = run_cut_in_dir(dir, "grid.png", grid_img, &lines, &cols, line_ids,
                             MAX_GRID_DIM * MAX_GRID_DIM);

  if (total <= 0 || lines <= 0 || cols <= 0)
    return NULL;

  Grid *g = malloc(sizeof(Grid));
  if (!g)
    return NULL;
  g->width = cols;
  g->height = lines;
  g->cells = malloc((size_t)(lines * cols) * sizeof(char));
  if (!g->cells) {
    free(g);
    return NULL;
  }
  memset(g->cells, 'A', (size_t)(lines * cols));

  int col_cursor[MAX_GRID_DIM] = {0};
  for (int i = 0; i < total; i++) {
    char lpath[512];
    int r = line_ids[i];
    int c = col_cursor[r]++;

    if (r >= 0 && r < lines && c >= 0 && c < cols) {
      snprintf(lpath, sizeof(lpath), "%s/letter/letters%d.png", dir, i + 1);
      g->cells[r * cols + c] = predict_letter_file(net, lpath);
    }
  }
  return g;
}

static void reconstruct_word(const Net *net, int idx,
                             const SDL_Surface *word_img, char *out_word,
                             size_t cap) {
  char dir[512];
  char img_name[128];
  int dummy_lines = 0;
  int dummy_cols = 0;
  int total;

  out_word[0] = '\0';
  snprintf(dir, sizeof(dir), "%s/word_%d", TEMP_WORK_DIR, idx);
  snprintf(img_name, sizeof(img_name), "word_%d.png", idx);
  total = run_cut_in_dir(dir, img_name, word_img, &dummy_lines, &dummy_cols,
                         NULL, (int)cap - 1);
  if (total <= 0)
    return;

  for (int i = 0; i < total && (size_t)i < cap - 1; i++) {
    char lpath[1024];
    snprintf(lpath, sizeof(lpath), "%s/letter/letters%d.png", dir, i + 1);
    out_word[i] = predict_letter_file(net, lpath);
    out_word[i + 1] = '\0';
  }
}

/* Is this pixel part of the drawing (not background)? */
static int is_ink(const SDL_Surface *s, int x, int y) {
  const Uint8 *row = (const Uint8 *)s->pixels + y * s->pitch;
  Uint8 r, g, b, a;
  SDL_GetRGBA(((const Uint32 *)row)[x], s->format, &r, &g, &b, &a);
  return a > 127 && (r + g + b) / 3 < 235;
}

/* Is there a straight stroke covering 1/4 of the image on line i?
   vert = 0: row i, vert = 1: column i. */
static int is_line(const SDL_Surface *s, int i, int vert) {
  int len = vert ? s->h : s->w;
  int run = 0;
  for (int j = 0; j < len; j++) {
    run = is_ink(s, vert ? i : j, vert ? j : i) ? run + 1 : 0;
    if (run > len / 4)
      return 1;
  }
  return 0;
}

/* Area between the first and last grid lines. Returns 0 if none is found. */
static int find_grid(const SDL_Surface *s, SDL_Rect *area) {
  int pos[2], size[2];

  for (int vert = 0; vert < 2; vert++) {
    int n = vert ? s->w : s->h;
    int first = 0, last = n - 1;
    while (first < n && !is_line(s, first, vert))
      first++;
    while (last > first && !is_line(s, last, vert))
      last--;
    if (last <= first)
      return 0;
    /* go to the middle of the thick outer lines */
    int a = first, b = last;
    while (a + 1 < last && is_line(s, a + 1, vert))
      a++;
    while (b - 1 > a && is_line(s, b - 1, vert))
      b--;
    pos[vert] = (first + a) / 2;
    size[vert] = (b + last) / 2 - pos[vert];
  }
  area->x = pos[1];
  area->w = size[1];
  area->y = pos[0];
  area->h = size[0];
  return 1;
}
/* Is there any ink in the rectangle (bounds included)? */
static int has_ink(const SDL_Surface *s, int x0, int y0, int x1, int y1) {
  for (int y = y0; y <= y1; y++)
    for (int x = x0; x <= x1; x++)
      if (is_ink(s, x, y))
        return 1;
  return 0;
}

/* Counts the characters of the text row top..bot and gives the x centre of
   the first one (fx) and of the last one (lx). */
static int split_row(const SDL_Surface *s, int top, int bot, int *fx, int *lx) {
  int n = 0, start = -1;

  for (int x = 0; x <= s->w; x++) {
    int ink = x < s->w && has_ink(s, x, top, x, bot);
    if (ink && start < 0) {
      start = x;
    } else if (!ink && start >= 0) {
      *lx = (start + x - 1) / 2;
      if (n++ == 0)
        *fx = *lx;
      start = -1;
    }
  }
  return n;
}

/* Grid without lines: looks for `rows` consecutive text rows of `cols`
   characters each, and gives the centres of the first and last cells. */
static int find_letters(const SDL_Surface *s, int cols, int rows,
                        SDL_Point *first, SDL_Point *last) {
  int top = -1, found = 0, sum_f = 0, sum_l = 0;

  for (int y = 0; y <= s->h; y++) {
    int ink = y < s->h && has_ink(s, 0, y, s->w - 1, y);
    if (ink && top < 0) {
      top = y;
    } else if (!ink && top >= 0) {
      int fx = 0, lx = 0;
      if (split_row(s, top, y - 1, &fx, &lx) == cols) {
        if (found == 0)
          first->y = (top + y - 1) / 2;
        last->y = (top + y - 1) / 2;
        sum_f += fx;
        sum_l += lx;
        if (++found == rows) {
          first->x = sum_f / rows;
          last->x = sum_l / rows;
          return 1;
        }
      } else {
        found = sum_f = sum_l = 0;
      }
      top = -1;
    }
  }
  return 0;
}

/* Centres of the first and last cells, with or without grid lines. */
static int find_cells(const SDL_Surface *s, int cols, int rows,
                      SDL_Point *first, SDL_Point *last) {
  SDL_Rect area;

  if (!find_grid(s, &area))
    return find_letters(s, cols, rows, first, last);
  first->x = area.x + area.w / (2 * cols);
  first->y = area.y + area.h / (2 * rows);
  last->x = area.x + (2 * cols - 1) * area.w / (2 * cols);
  last->y = area.y + (2 * rows - 1) * area.h / (2 * rows);
  return 1;
}
static void highlight(SDL_Surface *s, int x0, int y0, int x1, int y1, int rad) {
  const Uint8 hr = 0xB1, hg = 0x63, hb = 0xFF; /* #B163FF */
  double dx = x1 - x0;
  double dy = y1 - y0;
  double len = dx * dx + dy * dy; /* squared length of the segment */

  /* bounding box of the capsule, clipped to the image */
  int left = MAX(MIN(x0, x1) - rad, 0);
  int right = MIN(MAX(x0, x1) + rad, s->w - 1);
  int top = MAX(MIN(y0, y1) - rad, 0);
  int bot = MIN(MAX(y0, y1) + rad, s->h - 1);

  for (int y = top; y <= bot; y++) {
    Uint32 *row = (Uint32 *)((Uint8 *)s->pixels + y * s->pitch);
    for (int x = left; x <= right; x++) {
      /* t: position of the closest point on the segment, from 0 to 1 */
      double t = len > 0 ? ((x - x0) * dx + (y - y0) * dy) / len : 0;
      t = CLAMP(t, 0.0, 1.0);
      double ex = x - (x0 + t * dx);
      double ey = y - (y0 + t * dy);
      if (ex * ex + ey * ey > (double)rad * rad)
        continue;

      Uint8 r, g, b, a;
      SDL_GetRGBA(row[x], s->format, &r, &g, &b, &a);
      row[x] = SDL_MapRGBA(s->format, MIN(r, hr), MIN(g, hg), MIN(b, hb), a);
    }
  }
}
static SDL_Surface *build_result_surface(const SDL_Surface *base_img,
                                         const Grid *g, const SolvedWord *words,
                                         int n_words) {
  SDL_Surface *out = SDL_ConvertSurfaceFormat((SDL_Surface *)base_img,
                                              SDL_PIXELFORMAT_RGBA32, 0);
  if (!out)
    return NULL;

  if (SDL_MUSTLOCK(out) && SDL_LockSurface(out) != 0) {
    SDL_FreeSurface(out);
    return NULL;
  }

  SDL_Point first, last;
  if (g && g->width > 1 && g->height > 1 &&
      find_cells(out, g->width, g->height, &first, &last)) {
    int nx = g->width - 1, ny = g->height - 1; /* steps between end cells */
    int dx = last.x - first.x, dy = last.y - first.y;
    int rad = MIN(dx / nx, dy / ny) * 2 / 5;

    for (int i = 0; i < n_words; i++) {
      if (!words[i].found)
        continue;
      highlight(out, first.x + words[i].x0 * dx / nx,
                first.y + words[i].y0 * dy / ny,
                first.x + words[i].x1 * dx / nx,
                first.y + words[i].y1 * dy / ny, rad);
    }
  }

  if (SDL_MUSTLOCK(out))
    SDL_UnlockSurface(out);
  return out;
}
static void load_image(AppState *state, const char *path) {
  SDL_Surface *original = IMG_Load(path);

  if (!original) {
    show_error(state, IMG_GetError());
    return;
  }
  SDL_Surface *preview = make_preview(original, PREVIEW_MAX);
  if (!preview) {
    SDL_FreeSurface(original);
    show_error(state, "Cannot prepare the image preview.");
    return;
  }

  /* Drop the old image first so that resetting the slider does not
  ** trigger a useless rotation of it. */
  SDL_FreeSurface(state->original);
  SDL_FreeSurface(state->preview);
  state->original = NULL;
  state->preview = NULL;
  gtk_range_set_value(GTK_RANGE(state->rotation_slider), 0);

  state->original = original;
  state->preview = preview;
  g_free(state->current_image_path);
  state->current_image_path = g_strdup(path);

  g_clear_object(&state->solved_pixbuf);
  pane_set_pixbuf(&state->after, NULL);
  update_rotation(state);
  g_print("Loaded image: %s\n", path);
}

// click open button
static void on_open_clicked(GtkWidget *button __attribute__((unused)),
                            gpointer user_data) {
  AppState *state = (AppState *)user_data;

  GtkWidget *dialog = gtk_file_chooser_dialog_new(
      "Open Word Search Image", GTK_WINDOW(state->window),
      GTK_FILE_CHOOSER_ACTION_OPEN, "_Cancel", GTK_RESPONSE_CANCEL, "_Open",
      GTK_RESPONSE_ACCEPT, NULL);

  if (gtk_dialog_run(GTK_DIALOG(dialog)) == GTK_RESPONSE_ACCEPT) {
    char *path = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(dialog));

    load_image(state, path);
    g_free(path);
  }

  gtk_widget_destroy(dialog);
}

// called by the grid creator: opens the created grid like a normal image
static void on_grid_created(const char *path, gpointer user_data) {
  load_image((AppState *)user_data, path);
}

// click Create Grid button
static void on_create_grid_clicked(GtkWidget *button __attribute__((unused)),
                                   gpointer user_data) {
  AppState *state = (AppState *)user_data;

  gridgen_ui_open(GTK_WINDOW(state->window), on_grid_created, state);
}

// click Solve button
static void on_solve_clicked(GtkWidget *button __attribute__((unused)),
                             gpointer user_data) {
  AppState *state = (AppState *)user_data;
  const char *rot_path = TEMP_WORK_DIR "/rotated.png";
  SDL_Surface *rotated = NULL;
  Split *sp = NULL;
  Net *net = NULL;
  Grid *grid = NULL;
  SDL_Surface *result_surf = NULL;
  SolvedWord solved[MAX_WORDS];
  int n_words = 0;

  if (!state->original) {
    show_error(state, "No image loaded yet.");
    return;
  }
  if (ensure_dir(TEMP_WORK_DIR) != 0) {
    show_error(state, "Cannot create temporary working directory.");
    return;
  }

  double angle = gtk_range_get_value(GTK_RANGE(state->rotation_slider));
  g_print("Starting OCR and solving pipeline (rotation %.1f)...\n", angle);

  rotated = preprocess_rotate(state->original, angle);
  if (!rotated) {
    show_error(state, "Image rotation failed.");
    return;
  }
  if (IMG_SavePNG(rotated, rot_path) != 0) {
    SDL_FreeSurface(rotated);
    show_error(state, "Cannot save rotated image.");
    return;
  }

  sp = split_image(rot_path, NULL);
  if (!sp || !sp->grid) {
    SDL_FreeSurface(rotated);
    if (sp)
      split_free(sp);
    show_error(state, "Grid detection / split failed.");
    return;
  }

  net = nn_load(WEIGHTS_PATH);
  if (!net)
    g_print("Warning: could not load %s, using fallback letters.\n",
            WEIGHTS_PATH);

  grid = reconstruct_grid(net, sp->grid);
  if (!grid) {
    if (net)
      nn_free(net);
    split_free(sp);
    SDL_FreeSurface(rotated);
    show_error(state, "Grid reconstruction failed.");
    return;
  }

  n_words = sp->word_count < MAX_WORDS ? sp->word_count : MAX_WORDS;
  for (int i = 0; i < n_words; i++) {
    reconstruct_word(net, i + 1, sp->words[i], solved[i].word,
                     sizeof(solved[i].word));
    if (solved[i].word[0] != '\0') {
      SearchResult r = solver_find(grid, solved[i].word);
      solved[i].x0 = r.x0;
      solved[i].y0 = r.y0;
      solved[i].x1 = r.x1;
      solved[i].y1 = r.y1;
      solved[i].found = r.found;
      if (r.found)
        g_print("Found '%s': (%d,%d)(%d,%d)\n", solved[i].word, r.x0, r.y0,
                r.x1, r.y1);
      else
        g_print("Word '%s': Not found\n", solved[i].word);
    } else {
      solved[i].found = 0;
    }
  }

  result_surf = build_result_surface(rotated, grid, solved, n_words);
  if (result_surf) {
    GdkPixbuf *pb = surface_to_pixbuf(result_surf);

    g_clear_object(&state->solved_pixbuf);
    if (pb) {
      state->solved_pixbuf = g_object_ref(pb);
      pane_set_pixbuf(&state->after, pb);
    }
  } else
    show_error(state, "Could not render solved result.");

  grid_free(grid);
  if (net)
    nn_free(net);
  split_free(sp);
  SDL_FreeSurface(rotated);
  remove(rot_path);
  g_print("Grid solving finished.\n");
}

// Saves the solved grid image.
static void on_save_clicked(GtkWidget *button __attribute__((unused)),
                            gpointer user_data) {
  AppState *state = (AppState *)user_data;

  if (!state->solved_pixbuf) {
    show_error(state, "No solved grid available to save.");
    return;
  }

  GtkWidget *dialog = gtk_file_chooser_dialog_new(
      "Save Solved Grid", GTK_WINDOW(state->window),
      GTK_FILE_CHOOSER_ACTION_SAVE, "_Cancel", GTK_RESPONSE_CANCEL, "_Save",
      GTK_RESPONSE_ACCEPT, NULL);

  gtk_file_chooser_set_do_overwrite_confirmation(GTK_FILE_CHOOSER(dialog),
                                                 TRUE);
  gtk_file_chooser_set_current_name(GTK_FILE_CHOOSER(dialog),
                                    "solved_grid.png");

  if (gtk_dialog_run(GTK_DIALOG(dialog)) == GTK_RESPONSE_ACCEPT) {
    char *filename = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(dialog));
    GError *err = NULL;
    const char *type = "png";
    size_t len = strlen(filename);

    if (len >= 4 && g_ascii_strcasecmp(filename + len - 4, ".jpg") == 0)
      type = "jpeg";
    else if (len >= 5 && g_ascii_strcasecmp(filename + len - 5, ".jpeg") == 0)
      type = "jpeg";

    if (!gdk_pixbuf_save(state->solved_pixbuf, filename, type, &err, NULL)) {
      show_error(state, err ? err->message : "Failed to save image.");
      g_clear_error(&err);
    } else {
      g_print("Saved solved grid to: %s\n", filename);
    }
    g_free(filename);
  }

  gtk_widget_destroy(dialog);
}

/* ---------- window ---------- */

static GtkWidget *make_title(const char *text) {
  GtkWidget *label = gtk_label_new(NULL);
  char *markup = g_markup_printf_escaped("<b>%s</b>", text);

  gtk_label_set_markup(GTK_LABEL(label), markup);
  g_free(markup);
  return label;
}

static void shuffle_indices(unsigned int *order, unsigned int count) {
  for (unsigned int i = count; i > 1; i--) {
    unsigned int j = (unsigned int)rand() % i;
    unsigned int tmp = order[i - 1];

    order[i - 1] = order[j];
    order[j] = tmp;
  }
}

static double eval_accuracy(Net *net, const Dataset *set,
                            const unsigned int *order, unsigned int from,
                            unsigned int to, double *input) {
  unsigned int good = 0;

  for (unsigned int i = from; i < to; i++) {
    dataset_get(set, order[i], input);
    if (nn_predict(net, input) == (int)set->labels[order[i]])
      good++;
  }
  return to > from ? 100.0 * (double)good / (double)(to - from) : 0.0;
}

static double run_train_epoch(Net *net, const Dataset *set, unsigned int *order,
                              unsigned int count, double rate, double *input,
                              double *target) {
  double loss = 0.0;

  shuffle_indices(order, count);
  for (unsigned int i = 0; i < count; i++) {
    memset(target, 0, DATASET_CLASSES * sizeof(double));
    target[set->labels[order[i]]] = 1.0;
    dataset_get(set, order[i], input);
    loss += nn_train_step(net, input, target, rate);
  }
  return count > 0 ? loss / (double)count : 0.0;
}

/* Trains the neural network on a dataset file and saves WEIGHTS_PATH. */
static int train_from_dataset_file(AppState *state, const char *data_path) {
  Dataset *set = dataset_load(data_path);
  Net *net = NULL;
  unsigned int *order = NULL;
  double *input = NULL;
  double target[DATASET_CLASSES];
  unsigned int train_count;
  int ret = -1;

  if (!set) {
    show_error(state, "Cannot load dataset file.");
    return -1;
  }
  order = malloc((size_t)set->count * sizeof(unsigned int));
  input = malloc((size_t)set->size * sizeof(double));
  net = nn_create((int)set->size, TRAIN_HIDDEN, DATASET_CLASSES, TRAIN_SEED);
  if (!order || !input || !net) {
    show_error(state, "Memory or network allocation failed.");
    goto cleanup;
  }

  srand(TRAIN_SEED);
  for (unsigned int i = 0; i < set->count; i++)
    order[i] = i;
  shuffle_indices(order, set->count);
  train_count = set->count - set->count / 10;

  g_print("Training on %u samples (%u train, %u val)...\n", set->count,
          train_count, set->count - train_count);

  for (int e = 1; e <= TRAIN_EPOCHS; e++) {
    double loss = run_train_epoch(net, set, order, train_count, TRAIN_RATE,
                                  input, target);
    double valid =
        eval_accuracy(net, set, order, train_count, set->count, input);

    g_print("Epoch %d/%d - loss: %.4f - val: %.1f%%\n", e, TRAIN_EPOCHS, loss,
            valid);
  }

  if (nn_save(net, WEIGHTS_PATH) != 0) {
    show_error(state, "Failed to save weights.bin.");
    goto cleanup;
  }

  state->nn_trained = 1;
  g_print("Saved trained weights to %s\n", WEIGHTS_PATH);
  ret = 0;

cleanup:
  nn_free(net);
  free(order);
  free(input);
  dataset_free(set);
  return ret;
}

static void on_train_clicked(GtkWidget *button __attribute__((unused)),
                             gpointer user_data) {
  AppState *state = (AppState *)user_data;
  GtkWidget *dialog = gtk_file_chooser_dialog_new(
      "Select Dataset File", GTK_WINDOW(state->window),
      GTK_FILE_CHOOSER_ACTION_OPEN, "_Cancel", GTK_RESPONSE_CANCEL, "_Train",
      GTK_RESPONSE_ACCEPT, NULL);

  if (gtk_dialog_run(GTK_DIALOG(dialog)) == GTK_RESPONSE_ACCEPT) {
    char *path = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(dialog));
    train_from_dataset_file(state, path);
    g_free(path);
  }
  gtk_widget_destroy(dialog);
}

/* ---------- demos (hidden panel) ---------- */

static const char *demo_image_path(gpointer data) {
  return ((AppState *)data)->current_image_path;
}

static double demo_angle(gpointer data) {
  return gtk_range_get_value(GTK_RANGE(((AppState *)data)->rotation_slider));
}

static void demo_show_result(const char *png_path, gpointer data) {
  AppState *state = (AppState *)data;
  GdkPixbuf *pb = gdk_pixbuf_new_from_file(png_path, NULL);

  g_clear_object(&state->solved_pixbuf);
  pane_set_pixbuf(&state->after, pb);
}

// Main window initialization
static void activate(GtkApplication *app,
                     gpointer user_data __attribute__((unused))) {
  AppState *state = g_malloc0(sizeof(AppState));

  state->window = gtk_application_window_new(app);
  gtk_window_set_title(GTK_WINDOW(state->window), "OCR Word Search Solver");
  gtk_window_set_default_size(GTK_WINDOW(state->window), 1100, 700);

  GtkWidget *main_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
  gtk_container_add(GTK_CONTAINER(state->window), main_box);

  // Toolbar
  GtkWidget *toolbar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 5);
  gtk_box_pack_start(GTK_BOX(main_box), toolbar, FALSE, FALSE, 5);

  GtkWidget *btn_train = gtk_button_new_with_label("Train NN");
  gtk_box_pack_start(GTK_BOX(toolbar), btn_train, FALSE, FALSE, 0);
  GtkWidget *btn_open = gtk_button_new_with_label("Open Image");
  GtkWidget *btn_create = gtk_button_new_with_label("Create Grid");
  GtkWidget *btn_solve = gtk_button_new_with_label("Solve Grid");
  GtkWidget *btn_save = gtk_button_new_with_label("Save Result");
  gtk_box_pack_start(GTK_BOX(toolbar), btn_open, FALSE, FALSE, 0);
  gtk_box_pack_start(GTK_BOX(toolbar), btn_create, FALSE, FALSE, 0);
  gtk_box_pack_start(GTK_BOX(toolbar), btn_solve, FALSE, FALSE, 0);
  gtk_box_pack_start(GTK_BOX(toolbar), btn_save, FALSE, FALSE, 0);

  // Hidden panel with one button per demo, slid in by the Demos button
  DemoHost host = {demo_image_path, demo_angle, demo_show_result, state};
  GtkWidget *btn_demos = NULL;
  GtkWidget *demos = demos_ui_new(GTK_WINDOW(state->window), &host, &btn_demos);
  gtk_box_pack_end(GTK_BOX(toolbar), btn_demos, FALSE, FALSE, 5);
  gtk_box_pack_start(GTK_BOX(main_box), demos, FALSE, FALSE, 0);

  // Split view: before (left) | after OCR (right)
  GtkWidget *paned = gtk_paned_new(GTK_ORIENTATION_HORIZONTAL);
  gtk_box_pack_start(GTK_BOX(main_box), paned, TRUE, TRUE, 0);

  // Left: image + rotation slider
  GtkWidget *left = gtk_box_new(GTK_ORIENTATION_VERTICAL, 5);
  gtk_box_pack_start(GTK_BOX(left), make_title("Before"), FALSE, FALSE, 0);

  pane_init(&state->before, "Open an image to start");
  gtk_box_pack_start(GTK_BOX(left), state->before.area, TRUE, TRUE, 0);

  GtkWidget *rot_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 5);
  GtkWidget *label_rot = gtk_label_new("Rotation Angle:");
  state->rotation_slider =
      gtk_scale_new_with_range(GTK_ORIENTATION_HORIZONTAL, -180, 180, 0.1);
  gtk_scale_set_digits(GTK_SCALE(state->rotation_slider), 1);
  gtk_range_set_value(GTK_RANGE(state->rotation_slider), 0);
  gtk_scale_add_mark(GTK_SCALE(state->rotation_slider), 0, GTK_POS_BOTTOM,
                     NULL);
  GtkWidget *btn_auto = gtk_button_new_with_label("Auto rotation");
  GtkWidget *btn_reset = gtk_button_new_with_label("Reset");
  gtk_box_pack_start(GTK_BOX(rot_box), label_rot, FALSE, FALSE, 5);
  gtk_box_pack_start(GTK_BOX(rot_box), state->rotation_slider, TRUE, TRUE, 0);
  gtk_box_pack_start(GTK_BOX(rot_box), btn_auto, FALSE, FALSE, 5);
  gtk_box_pack_start(GTK_BOX(rot_box), btn_reset, FALSE, FALSE, 5);
  gtk_box_pack_start(GTK_BOX(left), rot_box, FALSE, FALSE, 5);

  // Right: OCR result
  GtkWidget *right = gtk_box_new(GTK_ORIENTATION_VERTICAL, 5);
  gtk_box_pack_start(GTK_BOX(right), make_title("After OCR"), FALSE, FALSE, 0);

  pane_init(&state->after, "OCR result will appear here");
  gtk_box_pack_start(GTK_BOX(right), state->after.area, TRUE, TRUE, 0);

  gtk_paned_pack1(GTK_PANED(paned), left, TRUE, FALSE);
  gtk_paned_pack2(GTK_PANED(paned), right, TRUE, FALSE);
  gtk_paned_set_position(GTK_PANED(paned), 550);

  g_signal_connect(btn_train, "clicked", G_CALLBACK(on_train_clicked), state);
  g_signal_connect(btn_open, "clicked", G_CALLBACK(on_open_clicked), state);
  g_signal_connect(btn_create, "clicked", G_CALLBACK(on_create_grid_clicked),
                   state);
  g_signal_connect(btn_solve, "clicked", G_CALLBACK(on_solve_clicked), state);
  g_signal_connect(btn_save, "clicked", G_CALLBACK(on_save_clicked), state);
  g_signal_connect(btn_auto, "clicked", G_CALLBACK(on_auto_clicked), state);
  g_signal_connect(btn_reset, "clicked", G_CALLBACK(on_reset_clicked), state);
  g_signal_connect(state->rotation_slider, "value-changed",
                   G_CALLBACK(on_rotation_changed), state);

  gtk_widget_show_all(state->window);
}

int main(int argc, char **argv) {
  IMG_Init(IMG_INIT_PNG | IMG_INIT_JPG);

  GtkApplication *app =
      gtk_application_new("fr.epita.ocr.solver", G_APPLICATION_DEFAULT_FLAGS);
  g_signal_connect(app, "activate", G_CALLBACK(activate), NULL);
  int status = g_application_run(G_APPLICATION(app), argc, argv);
  g_object_unref(app);
  IMG_Quit();
  return status;
}
