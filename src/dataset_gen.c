/*
** dataset_gen.c: builds the training set of the neural network.
**
** Every uppercase letter is drawn from TrueType fonts, turned into black
** and white like the real pictures (see preprocess_binarize), normalised
** with letter_prepare(), then slightly deformed to get variants.
**
** Usage: dataset-gen OUTPUT [-n VARIANTS] [-f MAX_FONTS] [-s SEED]
**                   FONT_OR_DIRECTORY...
*/
#define _POSIX_C_SOURCE 200809L

#include "../include/dataset.h"
#include "../include/letter_prep.h"

#include <SDL2/SDL.h>
#include <SDL2/SDL_ttf.h>
#include <ctype.h>
#include <dirent.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#define PATH_BUF 1024
#define PAD 3             /* white margin around a letter, like cut() */
#define MIN_POINTS 14     /* smallest font size drawn */
#define MAX_POINTS 44     /* largest font size drawn */

typedef struct
{
    char **items;
    int count;
    int size;
} Paths;

static void usage(const char *prog)
{
    fprintf(stderr, "Usage: %s OUTPUT [-n VARIANTS] [-f MAX_FONTS] ", prog);
    fprintf(stderr, "[-s SEED] FONT_OR_DIRECTORY...\n\n");
    fprintf(stderr, "OUTPUT   dataset file to write\n");
    fprintf(stderr, "-n       variants drawn per font and letter ");
    fprintf(stderr, "(default 4)\n");
    fprintf(stderr, "-f       use at most this many fonts, chosen ");
    fprintf(stderr, "with the seed (default: all)\n");
    fprintf(stderr, "-s       seed of the random generator (default 1)\n");
    fprintf(stderr, "FONT...  .ttf/.otf files, or directories searched ");
    fprintf(stderr, "recursively\n");
}

/* ---------- random numbers ---------- */

static double unif(double low, double high)
{
    return low + (high - low) * (rand() / ((double)RAND_MAX + 1.0));
}

/* ---------- list of fonts ---------- */

static int has_extension(const char *name, const char *ext)
{
    size_t len = strlen(name);
    size_t elen = strlen(ext);

    if (len <= elen)
        return 0;
    for (size_t i = 0; i < elen; i++)
        if (tolower((unsigned char)name[len - elen + i]) != ext[i])
            return 0;
    return 1;
}

/* Symbol fonts and italics would teach the network wrong shapes. */
static int is_unwanted(const char *path)
{
    static const char *bad[] = { "symbol", "dingbat", "wingding", "webding",
                                 "emoji", "icon", "italic", "oblique" };
    char low[PATH_BUF];
    size_t i = 0;

    for (; path[i] != '\0' && i + 1 < sizeof(low); i++)
        low[i] = (char)tolower((unsigned char)path[i]);
    low[i] = '\0';
    for (size_t k = 0; k < sizeof(bad) / sizeof(bad[0]); k++)
        if (strstr(low, bad[k]) != NULL)
            return 1;
    return 0;
}

static int paths_add(Paths *list, const char *path)
{
    if (list->count == list->size)
    {
        int size = list->size == 0 ? 64 : list->size * 2;
        char **items = realloc(list->items, (size_t)size * sizeof(char *));

        if (items == NULL)
            return -1;
        list->items = items;
        list->size = size;
    }
    list->items[list->count] = strdup(path);
    if (list->items[list->count] == NULL)
        return -1;
    list->count++;
    return 0;
}

static void collect_fonts(const char *path, Paths *list)
{
    struct stat info;

    if (lstat(path, &info) != 0)
        return;
    if (S_ISDIR(info.st_mode))
    {
        DIR *dir = opendir(path);
        char child[PATH_BUF];

        if (dir == NULL)
            return;
        for (struct dirent *e = readdir(dir); e != NULL; e = readdir(dir))
        {
            if (strcmp(e->d_name, ".") == 0 || strcmp(e->d_name, "..") == 0)
                continue;
            snprintf(child, sizeof(child), "%s/%s", path, e->d_name);
            collect_fonts(child, list);
        }
        closedir(dir);
    }
    else if ((has_extension(path, ".ttf") || has_extension(path, ".otf"))
             && !is_unwanted(path))
        paths_add(list, path);
}

static void paths_free(Paths *list)
{
    for (int i = 0; i < list->count; i++)
        free(list->items[i]);
    free(list->items);
}

/* ---------- drawing a letter ---------- */

/*
** One letter as a black and white picture with a white margin: the same
** kind of image as the ones cut out of a real grid.
*/
static SDL_Surface *draw_letter(TTF_Font *font, char letter)
{
    SDL_Color black = { 0, 0, 0, 255 };
    SDL_Surface *glyph = TTF_RenderGlyph_Blended(font, (Uint16)letter, black);
    SDL_Surface *src;
    SDL_Surface *out;

    if (glyph == NULL)
        return NULL;
    src = SDL_ConvertSurfaceFormat(glyph, SDL_PIXELFORMAT_RGBA32, 0);
    SDL_FreeSurface(glyph);
    if (src == NULL)
        return NULL;
    out = SDL_CreateRGBSurfaceWithFormat(0, src->w + 2 * PAD, src->h + 2 * PAD,
                                         32, SDL_PIXELFORMAT_RGBA32);
    if (out != NULL)
    {
        SDL_FillRect(out, NULL, SDL_MapRGBA(out->format, 255, 255, 255, 255));
        for (int y = 0; y < src->h; y++)
            for (int x = 0; x < src->w; x++)
            {
                const Uint8 *p = (const Uint8 *)src->pixels + y * src->pitch
                                 + 4 * x;
                Uint8 *q = (Uint8 *)out->pixels + (y + PAD) * out->pitch
                           + 4 * (x + PAD);

                if (p[3] >= 128)
                    q[0] = q[1] = q[2] = 0;
            }
    }
    SDL_FreeSurface(src);
    return out;
}

/* ---------- deformations of a normalised letter ---------- */

static double bilinear(const double *img, double x, double y)
{
    int x0 = (int)floor(x);
    int y0 = (int)floor(y);
    double fx = x - x0;
    double fy = y - y0;
    double value = 0.0;

    for (int j = 0; j < 2; j++)
        for (int i = 0; i < 2; i++)
        {
            int px = x0 + i;
            int py = y0 + j;
            double weight = (i ? fx : 1.0 - fx) * (j ? fy : 1.0 - fy);

            if (px >= 0 && py >= 0 && px < LETTER_SIZE && py < LETTER_SIZE)
                value += weight * img[py * LETTER_SIZE + px];
        }
    return value;
}

/*
** Rotation, scaling and shift around the centre, then a change of stroke
** thickness (gamma) and a little noise. Mimics the variations met on
** real pictures: slightly tilted grids, blur, thick or thin strokes.
*/
static void deform(const double *in, double *out)
{
    double angle = unif(-0.14, 0.14); /* about +-8 degrees */
    double scale = unif(0.88, 1.08);
    double dx = unif(-1.5, 1.5);
    double dy = unif(-1.5, 1.5);
    double gamma = unif(0.7, 1.4);
    double noise = rand() % 10 < 3 ? unif(0.02, 0.12) : 0.0;
    double centre = (LETTER_SIZE - 1) / 2.0;

    for (int y = 0; y < LETTER_SIZE; y++)
        for (int x = 0; x < LETTER_SIZE; x++)
        {
            double ox = x - centre - dx;
            double oy = y - centre - dy;
            double sx = (cos(angle) * ox + sin(angle) * oy) / scale + centre;
            double sy = (-sin(angle) * ox + cos(angle) * oy) / scale + centre;
            double value = pow(bilinear(in, sx, sy), gamma)
                           + unif(-noise, noise);

            out[y * LETTER_SIZE + x] = value < 0.0 ? 0.0
                                       : (value > 1.0 ? 1.0 : value);
        }
}

/* ---------- one font ---------- */

/*
** Draws the 26 letters with one font at one size. They are added to the
** set only if all of them could be drawn. Returns 1 if added, else 0.
*/
static int add_variant(Dataset *set, const char *path, int points, int bold,
                       int deformed)
{
    double letters[DATASET_CLASSES][LETTER_PIXELS];
    TTF_Font *font = TTF_OpenFont(path, points);
    int ok = font != NULL;

    if (ok)
        TTF_SetFontStyle(font, bold ? TTF_STYLE_BOLD : TTF_STYLE_NORMAL);
    for (int k = 0; ok && k < DATASET_CLASSES; k++)
    {
        SDL_Surface *img = NULL;
        double plain[LETTER_PIXELS];

        ok = TTF_GlyphIsProvided(font, (Uint16)('A' + k)) != 0;
        if (ok)
            img = draw_letter(font, (char)('A' + k));
        ok = img != NULL && letter_prepare(img, plain) == 0;
        if (ok && deformed)
            deform(plain, letters[k]);
        else if (ok)
            memcpy(letters[k], plain, sizeof(plain));
        if (img != NULL)
            SDL_FreeSurface(img);
    }
    if (font != NULL)
        TTF_CloseFont(font);
    for (int k = 0; ok && k < DATASET_CLASSES; k++)
        ok = dataset_add(set, k, letters[k]) == 0;
    return ok;
}

static int add_font(Dataset *set, const char *path, int variants)
{
    int added = 0;

    for (int v = 0; v < variants; v++)
    {
        /* variant 0: plain letters, the next ones are deformed */
        int points = v == 0 ? 28 : MIN_POINTS + rand() % (MAX_POINTS
                                                         - MIN_POINTS + 1);
        int bold = v > 0 && rand() % 4 == 0;

        added += add_variant(set, path, points, bold, v > 0);
    }
    return added;
}

static int by_path(const void *a, const void *b)
{
    return strcmp(*(char *const *)a, *(char *const *)b);
}

/*
** Sorting first makes the result independent of the order in which the
** directories are read: the same seed gives the same fonts everywhere.
*/
static void shuffle_fonts(Paths *list)
{
    qsort(list->items, (size_t)list->count, sizeof(char *), by_path);
    for (int i = list->count - 1; i > 0; i--)
    {
        int j = rand() % (i + 1);
        char *tmp = list->items[i];

        list->items[i] = list->items[j];
        list->items[j] = tmp;
    }
}

int main(int argc, char **argv)
{
    Paths fonts = { NULL, 0, 0 };
    const char *output = NULL;
    int variants = 4;
    int max_fonts = 0; /* 0 = no limit */
    unsigned int seed = 1;
    int used = 0;
    Dataset *set;

    for (int i = 1; i < argc; i++)
    {
        if (strcmp(argv[i], "-n") == 0 && i + 1 < argc)
            variants = atoi(argv[++i]);
        else if (strcmp(argv[i], "-f") == 0 && i + 1 < argc)
            max_fonts = atoi(argv[++i]);
        else if (strcmp(argv[i], "-s") == 0 && i + 1 < argc)
            seed = (unsigned int)atoi(argv[++i]);
        else if (output == NULL)
            output = argv[i];
        else
            collect_fonts(argv[i], &fonts);
    }
    if (output == NULL || variants < 1 || TTF_Init() != 0)
    {
        usage(argv[0]);
        return 1;
    }
    if (fonts.count == 0)
    {
        fprintf(stderr, "No usable font found\n");
        usage(argv[0]);
        TTF_Quit();
        return 1;
    }
    srand(seed);
    shuffle_fonts(&fonts);
    set = dataset_create(LETTER_PIXELS);
    for (int i = 0; set != NULL && i < fonts.count; i++)
    {
        if (max_fonts > 0 && used >= max_fonts)
            break;
        if (add_font(set, fonts.items[i], variants) > 0)
            used++;
    }
    if (set == NULL || set->count == 0 || dataset_save(set, output) != 0)
        fprintf(stderr, "Could not build or save %s\n", output);
    else
        printf("%d fonts used (%d found), %u samples written to %s\n", used,
               fonts.count, set->count, output);
    dataset_free(set);
    paths_free(&fonts);
    TTF_Quit();
    return 0;
}
