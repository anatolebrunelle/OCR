/* Word search generator: hides words in a grid, fills the rest at random. */

#include "../include/gridgen.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

#define PLACE_TRIES 400

/* Own generator, so the global rand() state is left alone. */
static unsigned int next_random(unsigned int *state)
{
    *state ^= *state << 13;
    *state ^= *state >> 17;
    *state ^= *state << 5;
    return *state;
}

size_t gridgen_normalize(const char *raw, char *out, size_t cap)
{
    size_t len = 0;

    if (cap == 0)
        return 0;
    for (; raw && *raw && len + 1 < cap; raw++)
        if (isalpha((unsigned char)*raw))
            out[len++] = (char)toupper((unsigned char)*raw);
    out[len] = '\0';
    return len;
}

static int build_directions(int flags, int dirs[8][2])
{
    int n = 0;

    dirs[n][0] = 1, dirs[n++][1] = 0;
    dirs[n][0] = 0, dirs[n++][1] = 1;
    if (flags & GRIDGEN_BACKWARDS)
    {
        dirs[n][0] = -1, dirs[n++][1] = 0;
        dirs[n][0] = 0, dirs[n++][1] = -1;
    }
    if (flags & GRIDGEN_DIAGONALS)
    {
        dirs[n][0] = 1, dirs[n++][1] = 1;
        dirs[n][0] = 1, dirs[n++][1] = -1;
        if (flags & GRIDGEN_BACKWARDS)
        {
            dirs[n][0] = -1, dirs[n++][1] = -1;
            dirs[n][0] = -1, dirs[n++][1] = 1;
        }
    }
    return n;
}

/* The word fits if every cell is free or already holds the same letter. */
static int fits(const Grid *g, const char *word, int x, int y, int dx, int dy)
{
    int len = (int)strlen(word);
    int ex = x + dx * (len - 1);
    int ey = y + dy * (len - 1);

    if (ex < 0 || ex >= g->width || ey < 0 || ey >= g->height)
        return 0;
    for (int i = 0; i < len; i++)
    {
        char c = g->cells[(y + dy * i) * g->width + x + dx * i];

        if (c != '\0' && c != word[i])
            return 0;
    }
    return 1;
}

static int place_word(Grid *g, const char *word, const int dirs[8][2],
    int n_dirs, unsigned int *rng, GridgenWord *out)
{
    int len = (int)strlen(word);

    for (int t = 0; t < PLACE_TRIES; t++)
    {
        const int *d = dirs[next_random(rng) % (unsigned int)n_dirs];
        int x = (int)(next_random(rng) % (unsigned int)g->width);
        int y = (int)(next_random(rng) % (unsigned int)g->height);

        if (!fits(g, word, x, y, d[0], d[1]))
            continue;
        for (int i = 0; i < len; i++)
            g->cells[(y + d[1] * i) * g->width + x + d[0] * i] = word[i];
        out->placed = 1;
        out->x0 = x;
        out->y0 = y;
        out->x1 = x + d[0] * (len - 1);
        out->y1 = y + d[1] * (len - 1);
        return 1;
    }
    return 0;
}

Grid *gridgen_create(int width, int height, const char *const *words, int n,
    int flags, unsigned int seed, GridgenWord *placements)
{
    int dirs[8][2];
    int n_dirs = build_directions(flags, dirs);
    unsigned int rng = seed ? seed : 1u;
    Grid *g;
    int *order;

    if (width <= 0 || height <= 0 || n < 0)
        return NULL;
    g = malloc(sizeof(Grid));
    if (!g)
        return NULL;
    g->width = width;
    g->height = height;
    g->cells = calloc((size_t)width * (size_t)height, 1);
    order = malloc((size_t)(n > 0 ? n : 1) * sizeof(int));
    if (!g->cells || !order)
    {
        free(order);
        grid_free(g);
        return NULL;
    }

    /* Longest words first: they are the hardest to place. */
    for (int i = 0; i < n; i++)
        order[i] = i;
    for (int i = 1; i < n; i++)
    {
        int key = order[i];
        int j = i - 1;

        while (j >= 0 && strlen(words[order[j]]) < strlen(words[key]))
        {
            order[j + 1] = order[j];
            j--;
        }
        order[j + 1] = key;
    }

    for (int i = 0; i < n; i++)
    {
        GridgenWord tmp = { 0, 0, 0, 0, 0 };
        GridgenWord *slot = placements ? &placements[order[i]] : &tmp;

        *slot = tmp;
        if (words[order[i]][0] != '\0')
            place_word(g, words[order[i]], dirs, n_dirs, &rng, slot);
    }
    free(order);

    for (int i = 0; i < width * height; i++)
        if (g->cells[i] == '\0')
            g->cells[i] = (char)('A' + next_random(&rng) % 26);
    return g;
}
