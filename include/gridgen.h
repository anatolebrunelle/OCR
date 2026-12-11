#ifndef GRIDGEN_H
#define GRIDGEN_H

#include "grid.h"
#include <stddef.h>

#define GRIDGEN_MAX_WORDS 64
#define GRIDGEN_MAX_WORD_LEN 64

/* Direction flags. Left-to-right and top-to-bottom are always allowed. */
#define GRIDGEN_DIAGONALS 1
#define GRIDGEN_BACKWARDS 2

/* Where a word was put in the grid (placed = 0 when it did not fit). */
typedef struct {
    int placed;
    int x0, y0;
    int x1, y1;
} GridgenWord;

/* Keeps only the letters of raw, in upper case, without accents.
** Returns the length written in out (always NUL terminated). */
size_t gridgen_normalize(const char *raw, char *out, size_t cap);

/* Builds a width x height grid, hides the n words in it and fills the rest
** with random letters. The same seed gives the same grid.
** words must already be normalized. placements (n entries, may be NULL)
** receives the position of each word. Returns NULL on bad arguments. */
Grid *gridgen_create(int width, int height, const char *const *words, int n,
    int flags, unsigned int seed, GridgenWord *placements);

#endif
