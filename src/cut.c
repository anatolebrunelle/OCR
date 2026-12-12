#include "../include/cut.h"

/* ---------- pixel part ---------- */
//basicaly  get_pixel
Uint32 pix(const SDL_Surface *s, int x, int y)
{
    const Uint32 *p = s->pixels;

    return p[y * (s->pitch / 4) + x];
}

/* seen = already visited, stk = stack, col = colour */
// fl -> flood fill -> research with neighbours
struct rect fl(const SDL_Surface *s, unsigned char *seen, int *stk, int x,
               int y)
{
    const int dx[4] = { 1, -1, 0, 0 };
    const int dy[4] = { 0, 0, 1, -1 };
    struct rect r = { x, y, x, y };
    Uint32 col = pix(s, x, y);
    int top = 0;
    stk[top++] = y * s->w + x;
    seen[y * s->w + x] = 1;
    while (top > 0)
    {
        int id = stk[--top];
        int cx = id % s->w; /* cx = current x */
        int cy = id / s->w; /* cy = current y */
        int i;

        if (cx < r.x1)
            r.x1 = cx;
        if (cx > r.x2)
            r.x2 = cx;
        if (cy < r.y1)
            r.y1 = cy;
        if (cy > r.y2)
            r.y2 = cy;
        for (i = 0; i < 4; i++)
        {
            int nx = cx + dx[i]; /* nx = next x */
            int ny = cy + dy[i]; /* ny = next y */

            if (nx < 0 || ny < 0 || nx >= s->w || ny >= s->h)
                continue;
            if (seen[ny * s->w + nx] || pix(s, nx, ny) != col)
                continue;
            seen[ny * s->w + nx] = 1;
            stk[top++] = ny * s->w + nx;
        }
    }
    return r;
}
// mark pixels visited
void mark(const SDL_Surface *s, unsigned char *seen, struct rect r)
{
    int x;
    int y;

    for (y = r.y1; y <= r.y2; y++)
        for (x = r.x1; x <= r.x2; x++)
            seen[y * s->w + x] = 1;
}

//save result

int sv(SDL_Surface *s, struct rect r, int n)
{
    char path[64];
    SDL_Rect area; /* area = zone to copy */
    SDL_Surface *out;
    int ret;

    area.x = r.x1;
    area.y = r.y1;
    area.w = r.x2 - r.x1 + 1;
    area.h = r.y2 - r.y1 + 1;
    out = SDL_CreateRGBSurfaceWithFormat(0, area.w, area.h, 32,
                                         SDL_PIXELFORMAT_ARGB8888);
    if (out == NULL)
        return -1;
    SDL_SetSurfaceBlendMode(s, SDL_BLENDMODE_NONE);
    snprintf(path, sizeof(path), DIR "/letters%d.png", n);
    ret = SDL_BlitSurface(s, &area, out, NULL);
    if (ret == 0)
        ret = IMG_SavePNG(out, path);
    SDL_FreeSurface(out);
    return ret == 0 ? 0 : -1;
}
// is colour : return 0 if is opaque
int isc(const SDL_Surface *s, int x, int y)
{
    Uint8 r; /* r = red */
    Uint8 g; /* g = green */
    Uint8 b; /* b = blue */
    Uint8 a; /* a = alpha */

    SDL_GetRGBA(pix(s, x, y), s->format, &r, &g, &b, &a);
    return a != 0 && !(r == g && g == b);
}

// remove the coloured rectangle after detection
struct rect inn(const SDL_Surface *s, struct rect r)
{
    Uint32 col = pix(s, r.x1, r.y1); /* col = colour of the frame */
    struct rect in = r;              /* in = inner rectangle */
    int t = 0;                       /* t = thickness of the frame */

    while (r.x1 + t <= r.x2 && r.y1 + t <= r.y2
           && pix(s, r.x1 + t, r.y1 + t) == col)
        t++;
    in.x1 += t;
    in.y1 += t;
    in.x2 -= t;
    in.y2 -= t;
    if (in.x1 > in.x2 || in.y1 > in.y2)
        return r;
    return in;
}

/* A letter found in the image and the text line it belongs to. */
struct found
{
    struct rect r;
    int line;
};

/* Flood fills the frames and stores their inner rectangles. */
static int collect(SDL_Surface *s, struct found **list, int *count)
{
    unsigned char *seen = calloc((size_t)s->w * (size_t)s->h, 1);
    int *stk = malloc((size_t)s->w * (size_t)s->h * sizeof(int));
    int size = 0;
    int ret = seen != NULL && stk != NULL ? 0 : -1;

    *list = NULL;
    *count = 0;
    for (int y = 0; ret == 0 && y < s->h; y++)
    {
        for (int x = 0; ret == 0 && x < s->w; x++)
        {
            struct rect r; /* r = rectangle found */

            if (seen[y * s->w + x] || !isc(s, x, y))
                continue;
            r = fl(s, seen, stk, x, y);
            mark(s, seen, r);
            if (*count == size)
            {
                size = size == 0 ? 64 : size * 2;
                struct found *bigger = realloc(*list, size * sizeof(**list));

                if (bigger == NULL)
                    ret = -1;
                else
                    *list = bigger;
            }
            if (ret == 0)
            {
                (*list)[*count].r = inn(s, r);
                (*count)++;
            }
        }
    }
    free(seen);
    free(stk);
    return ret;
}

/* Sort by vertical centre (y1 + y2 is twice the centre). */
static int by_centre(const void *a, const void *b)
{
    const struct found *fa = a;
    const struct found *fb = b;

    return (fa->r.y1 + fa->r.y2) - (fb->r.y1 + fb->r.y2);
}

/* Sort by line, then from left to right. */
static int by_line(const void *a, const void *b)
{
    const struct found *fa = a;
    const struct found *fb = b;

    if (fa->line != fb->line)
        return fa->line - fb->line;
    return fa->r.x1 - fb->r.x1;
}

static int by_height(const void *a, const void *b)
{
    return *(const int *)a - *(const int *)b;
}

/*
** Puts the letters in reading order: the lines from top to bottom, then
** the letters of a line from left to right. Two letters are on the same
** line when their centres differ by less than half the median height.
** Sorting on the first pixel (flood fill order) is not enough: a round
** letter can start one pixel above its left neighbour.
*/
static void reading_order(struct found *list, int count)
{
    int *heights = malloc((size_t)count * sizeof(int));
    int median = 1;
    int line = 0;
    int first = 0; /* first = vertical centre (x2) of the line */

    if (heights != NULL)
    {
        for (int i = 0; i < count; i++)
            heights[i] = list[i].r.y2 - list[i].r.y1 + 1;
        qsort(heights, (size_t)count, sizeof(int), by_height);
        median = heights[count / 2];
        free(heights);
    }
    qsort(list, (size_t)count, sizeof(*list), by_centre);
    for (int i = 0; i < count; i++)
    {
        int centre = list[i].r.y1 + list[i].r.y2;

        if (i == 0 || centre - first > median)
        {
            line = i == 0 ? 0 : line + 1;
            first = centre;
        }
        list[i].line = line;
    }
    qsort(list, (size_t)count, sizeof(*list), by_line);
}

/* Appends "n line x1 y1 x2 y2" to the position file of the pieces. */
static int save_position(const struct found *f, int n)
{
    FILE *file = fopen(DIR "/positions.txt", "a");

    if (file == NULL)
        return -1;
    fprintf(file, "%d %d %d %d %d %d\n", n, f->line, f->r.x1, f->r.y1,
            f->r.x2, f->r.y2);
    return fclose(file) == 0 ? 0 : -1;
}

/*
** Reads the exact boxes written by detect_char. A box is widened by one
** pixel, like the inner rectangle of a frame, so that a letter always has a
** thin white margin (a letter such as I would otherwise touch the border).
*/
static int collect_boxes(const SDL_Surface *s, struct found **list, int *count)
{
    FILE *file = fopen(BOXES, "r");
    int size = 0;
    struct rect r;

    *list = NULL;
    *count = 0;
    if (file == NULL)
        return -1;
    while (fscanf(file, "%d %d %d %d", &r.x1, &r.y1, &r.x2, &r.y2) == 4)
    {
        if (r.x1 < 0 || r.y1 < 0 || r.x2 >= s->w || r.y2 >= s->h
            || r.x1 > r.x2 || r.y1 > r.y2)
            continue;
        r.x1 = r.x1 > 0 ? r.x1 - 1 : 0;
        r.y1 = r.y1 > 0 ? r.y1 - 1 : 0;
        r.x2 = r.x2 < s->w - 1 ? r.x2 + 1 : s->w - 1;
        r.y2 = r.y2 < s->h - 1 ? r.y2 + 1 : s->h - 1;
        if (*count == size)
        {
            size = size == 0 ? 64 : size * 2;
            struct found *bigger = realloc(*list, size * sizeof(**list));

            if (bigger == NULL)
            {
                fclose(file);
                return -1;
            }
            *list = bigger;
        }
        (*list)[*count].r = r;
        (*count)++;
    }
    fclose(file);
    return *count > 0 ? 0 : -1;
}

/* Saves the letters of list, cropped in src, in reading order. */
static int save_all(SDL_Surface *src, struct found *list, int count)
{
    int ret = 0;

    reading_order(list, count);
    for (int i = 0; ret == 0 && i < count; i++)
    {
        ret = sv(src, list[i].r, i + 1);
        if (ret == 0)
            ret = save_position(&list[i], i + 1);
    }
    return ret;
}

/*
** Cuts every letter. They are numbered in reading order (letters1.png is
** the first letter of the first line) and positions.txt gives, for each
** one, its line number and its position in the image.
*/
int scan(SDL_Surface *s)
{
    struct found *list;
    int count;
    int ret = collect(s, &list, &count);

    if (ret == 0)
        ret = save_all(s, list, count);
    free(list);
    return ret;
}

/*
** Cuts from the clean image with the exact boxes of detect_char. Returns -1
** when they are not there (or do not match to_cut.png): the caller then
** reads the frames.
*/
static int scan_boxes(const SDL_Surface *framed)
{
    SDL_Surface *raw = IMG_Load(CLEAN);
    SDL_Surface *clean = NULL;
    struct found *list = NULL;
    int count = 0;
    int ret = -1;

    if (raw == NULL)
        return -1;
    clean = SDL_ConvertSurfaceFormat(raw, SDL_PIXELFORMAT_ARGB8888, 0);
    SDL_FreeSurface(raw);
    if (clean != NULL && clean->w == framed->w && clean->h == framed->h
        && collect_boxes(clean, &list, &count) == 0)
        ret = save_all(clean, list, count);
    free(list);
    SDL_FreeSurface(clean);
    return ret;
}

// main function called in main
int cut(void)
{
    SDL_Surface *raw; /* raw = image as loaded */
    SDL_Surface *img; /* img = image converted */
    int ret = -1;

    if (!(IMG_Init(IMG_INIT_PNG) & IMG_INIT_PNG))
    {
        fprintf(stderr, SRC " failed\n");
        return -1;
    }
    raw = IMG_Load(SRC);
    if (raw != NULL)
    {
        img = SDL_ConvertSurfaceFormat(raw, SDL_PIXELFORMAT_ARGB8888, 0);
        SDL_FreeSurface(raw);
        if (img != NULL)
        {
            if (system("mkdir -p " DIR) == 0)
            {
                remove(DIR "/positions.txt");
                ret = scan_boxes(img);
                if (ret != 0)
                {
                    remove(DIR "/positions.txt");
                    ret = scan(img);
                }
            }
            SDL_FreeSurface(img);
        }
    }
    IMG_Quit();
    if (ret != 0)
        fprintf(stderr, SRC " failed\n");
    return ret;
}

int main(void){
    cut();
    return 0;
    
}
