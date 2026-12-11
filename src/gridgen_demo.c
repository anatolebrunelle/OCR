/* Prints a generated word search: gridgen-demo WIDTH HEIGHT [-d] [-b] [-s SEED] WORD... */

#include "../include/gridgen.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv)
{
    char words[GRIDGEN_MAX_WORDS][GRIDGEN_MAX_WORD_LEN + 1];
    const char *list[GRIDGEN_MAX_WORDS];
    GridgenWord pl[GRIDGEN_MAX_WORDS];
    unsigned int seed = 1;
    int flags = 0;
    int n = 0;

    if (argc < 3)
    {
        fprintf(stderr, "Usage: %s WIDTH HEIGHT [-d] [-b] [-s SEED] WORD...\n",
            argv[0]);
        return 1;
    }
    for (int i = 3; i < argc; i++)
    {
        if (strcmp(argv[i], "-d") == 0)
            flags |= GRIDGEN_DIAGONALS;
        else if (strcmp(argv[i], "-b") == 0)
            flags |= GRIDGEN_BACKWARDS;
        else if (strcmp(argv[i], "-s") == 0 && i + 1 < argc)
            seed = (unsigned int)strtoul(argv[++i], NULL, 10);
        else if (n < GRIDGEN_MAX_WORDS
            && gridgen_normalize(argv[i], words[n], sizeof(words[n])) > 0)
        {
            list[n] = words[n];
            n++;
        }
    }
    Grid *g = gridgen_create(atoi(argv[1]), atoi(argv[2]), list, n, flags,
        seed, pl);

    if (!g)
    {
        fprintf(stderr, "Error: invalid size\n");
        return 1;
    }
    for (int y = 0; y < g->height; y++)
        printf("%.*s\n", g->width, g->cells + y * g->width);
    for (int i = 0; i < n; i++)
    {
        if (pl[i].placed)
            printf("%s: (%d,%d)(%d,%d)\n", list[i], pl[i].x0, pl[i].y0,
                pl[i].x1, pl[i].y1);
        else
            printf("%s: not placed\n", list[i]);
    }
    grid_free(g);
    return 0;
}
