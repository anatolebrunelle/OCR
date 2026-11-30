#include "../include/letter_prep.h"

#include <SDL2/SDL_image.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#define BOX 20           /* the letter is scaled to fit a BOX x BOX square */
#define INK_LEVEL 0.5    /* a pixel darker than this belongs to the letter */

/* Darkness of every pixel in [0, 1]: 1 = black. Transparent = background. */
static double *darkness_map(const SDL_Surface *letter)
{
    SDL_Surface *rgba = SDL_ConvertSurfaceFormat((SDL_Surface *)letter,
                                                 SDL_PIXELFORMAT_RGBA32, 0);
    double *map;

    if (rgba == NULL)
        return NULL;
    map = malloc((size_t)rgba->w * (size_t)rgba->h * sizeof(double));
    for (int y = 0; map != NULL && y < rgba->h; y++)
    {
        const Uint8 *row = (const Uint8 *)rgba->pixels + y * rgba->pitch;

        for (int x = 0; x < rgba->w; x++)
        {
            double gray = (0.299 * row[4 * x] + 0.587 * row[4 * x + 1]
                           + 0.114 * row[4 * x + 2]) / 255.0;
            double alpha = row[4 * x + 3] / 255.0;

            map[y * rgba->w + x] = (1.0 - gray) * alpha;
        }
    }
    SDL_FreeSurface(rgba);
    return map;
}

/* White letters on a black background: swap so that ink is always high. */
static void fix_polarity(double *map, int w, int h)
{
    double sum = 0.0;
    int count = 0;

    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++)
            if (x == 0 || y == 0 || x == w - 1 || y == h - 1)
            {
                sum += map[y * w + x];
                count++;
            }
    if (sum / count > 0.5)
        for (int i = 0; i < w * h; i++)
            map[i] = 1.0 - map[i];
}

/* Bounding box of the ink. Returns -1 if there is none. */
static int ink_box(const double *map, int w, int h, int box[4])
{
    int found = 0;

    box[0] = w;
    box[1] = h;
    box[2] = -1;
    box[3] = -1;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++)
            if (map[y * w + x] > INK_LEVEL)
            {
                found = 1;
                box[0] = x < box[0] ? x : box[0];
                box[1] = y < box[1] ? y : box[1];
                box[2] = x > box[2] ? x : box[2];
                box[3] = y > box[3] ? y : box[3];
            }
    return found ? 0 : -1;
}

/* Bilinear sample at a real position; pixels outside count as background. */
static double sample(const double *map, int w, int h, double x, double y)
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

            if (px >= 0 && py >= 0 && px < w && py < h)
                value += weight * map[py * w + px];
        }
    return value;
}

/*
** Fills out with the ink box resampled by a factor scale and centred.
** Each output pixel averages several samples when the letter is shrunk.
*/
static void resample(const double *map, int w, int h, const int box[4],
                     double scale, double *out)
{
    double cx = (box[0] + box[2] + 1) / 2.0; /* centre of the ink box */
    double cy = (box[1] + box[3] + 1) / 2.0;
    int steps = scale < 1.0 ? (int)ceil(1.0 / scale) : 1;

    for (int y = 0; y < LETTER_SIZE; y++)
        for (int x = 0; x < LETTER_SIZE; x++)
        {
            double sum = 0.0;

            for (int j = 0; j < steps; j++)
                for (int i = 0; i < steps; i++)
                {
                    double ox = x + (i + 0.5) / steps - LETTER_SIZE / 2.0;
                    double oy = y + (j + 0.5) / steps - LETTER_SIZE / 2.0;

                    sum += sample(map, w, h, cx + ox / scale - 0.5,
                                  cy + oy / scale - 0.5);
                }
            sum /= steps * steps;
            out[y * LETTER_SIZE + x] = sum > 1.0 ? 1.0 : sum;
        }
}

int letter_prepare(const SDL_Surface *letter, double *out)
{
    int box[4];
    int w;
    int h;
    double scale;
    double *map;

    if (letter == NULL || out == NULL || letter->w <= 0 || letter->h <= 0)
        return -1;
    w = letter->w;
    h = letter->h;
    map = darkness_map(letter);
    if (map == NULL)
        return -1;
    fix_polarity(map, w, h);
    if (ink_box(map, w, h, box) != 0)
    {
        free(map);
        return -1;
    }
    scale = (double)BOX / fmax(box[2] - box[0] + 1, box[3] - box[1] + 1);
    resample(map, w, h, box, scale, out);
    free(map);
    return 0;
}

int letter_load(const char *path, double *out)
{
    SDL_Surface *img = IMG_Load(path);
    int ret;

    if (img == NULL)
        return -1;
    ret = letter_prepare(img, out);
    SDL_FreeSurface(img);
    return ret;
}

void letter_print(const double *in)
{
    static const char shades[] = " .:-=+*#%@";

    for (int y = 0; y < LETTER_SIZE; y++)
    {
        for (int x = 0; x < LETTER_SIZE; x++)
        {
            int level = (int)(in[y * LETTER_SIZE + x] * 9.0 + 0.5);

            putchar(shades[level]);
            putchar(shades[level]);
        }
        putchar('\n');
    }
}
