/*
** dataset_import.c: second way of building the training set, from a folder
** of letter images (instead of drawing the letters from fonts).
**
** The folder holds one sub-folder per letter, named C<LETTER> (CA, CB, ...
** CZ), each one full of images of that letter, for example the
** "94-Class-ASCII-Image-OCR-Data" repository. A sub-folder named with the
** bare letter (A, B, ...) works too. Other folders are ignored.
**
** Every image goes through the same steps as a letter cut out of a real
** grid: black and white (preprocess_binarize), then letter_prepare().
**
** Usage: dataset-import OUTPUT [-n VARIANTS] [-m MAX_PER_LETTER] [-s SEED]
**                       [-a DATASET] [-g] DIRECTORY
*/
#define _POSIX_C_SOURCE 200809L

#include "../include/augment.h"
#include "../include/dataset.h"
#include "../include/letter_prep.h"
#include "../include/preprocessing.h"

#include <SDL2/SDL_image.h>
#include <ctype.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#define PATH_BUF 1024

typedef struct
{
    char **items;
    int count;
    int size;
} Paths;

static void usage(const char *prog)
{
    fprintf(stderr, "Usage: %s OUTPUT [-n VARIANTS] [-m MAX_PER_LETTER] ",
            prog);
    fprintf(stderr, "[-s SEED] [-a DATASET] [-g] DIRECTORY\n\n");
    fprintf(stderr, "OUTPUT     dataset file to write\n");
    fprintf(stderr, "DIRECTORY  one sub-folder per letter: CA, CB, ... CZ\n");
    fprintf(stderr, "-n         samples per image: the image itself, then ");
    fprintf(stderr, "deformed copies (default 1)\n");
    fprintf(stderr, "-m         use at most this many images per letter, ");
    fprintf(stderr, "chosen with the seed (default: all)\n");
    fprintf(stderr, "-s         seed of the random generator (default 1)\n");
    fprintf(stderr, "-a         start from this dataset (for example one ");
    fprintf(stderr, "made by dataset-gen) and add to it\n");
    fprintf(stderr, "-g         keep the gray levels instead of turning the ");
    fprintf(stderr, "image black and white\n");
}

/* ---------- list of images ---------- */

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

static void paths_free(Paths *list)
{
    for (int i = 0; i < list->count; i++)
        free(list->items[i]);
    free(list->items);
    list->items = NULL;
    list->count = 0;
    list->size = 0;
}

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

static int is_image(const char *name)
{
    return has_extension(name, ".png") || has_extension(name, ".jpg")
           || has_extension(name, ".jpeg");
}

static int is_directory(const char *path)
{
    struct stat info;

    return stat(path, &info) == 0 && S_ISDIR(info.st_mode);
}

static int by_path(const void *a, const void *b)
{
    return strcmp(*(char *const *)a, *(char *const *)b);
}

/* Sorted list of the images of one folder (not searched recursively). */
static void collect_images(const char *dir_path, Paths *list)
{
    DIR *dir = opendir(dir_path);
    char child[PATH_BUF];

    if (dir == NULL)
        return;
    for (struct dirent *e = readdir(dir); e != NULL; e = readdir(dir))
    {
        if (!is_image(e->d_name))
            continue;
        snprintf(child, sizeof(child), "%s/%s", dir_path, e->d_name);
        paths_add(list, child);
    }
    closedir(dir);
    /* sorted, so that the same seed gives the same set everywhere */
    qsort(list->items, (size_t)list->count, sizeof(char *), by_path);
}

/* The folder of a letter in root: CA or A. Returns 1 and fills path. */
static int letter_folder(const char *root, int k, char *path, size_t cap)
{
    snprintf(path, cap, "%s/C%c", root, 'A' + k);
    if (is_directory(path))
        return 1;
    snprintf(path, cap, "%s/%c", root, 'A' + k);
    return is_directory(path);
}

static int count_letter_folders(const char *root)
{
    char path[PATH_BUF];
    int found = 0;

    for (int k = 0; k < DATASET_CLASSES; k++)
        found += letter_folder(root, k, path, sizeof(path));
    return found;
}

/*
** The folder to read: root itself, or else the first folder below it (up to
** `depth` levels, an archive often adds some) that holds letter folders.
*/
static int find_root(const char *root, int depth, char *found, size_t cap)
{
    DIR *dir;
    char child[PATH_BUF];

    if (count_letter_folders(root) > 0)
    {
        snprintf(found, cap, "%s", root);
        return 1;
    }
    dir = depth > 0 ? opendir(root) : NULL;
    if (dir == NULL)
        return 0;
    for (struct dirent *e = readdir(dir); e != NULL; e = readdir(dir))
    {
        if (e->d_name[0] == '.')
            continue;
        snprintf(child, sizeof(child), "%s/%s", root, e->d_name);
        if (is_directory(child) && find_root(child, depth - 1, found, cap))
        {
            closedir(dir);
            return 1;
        }
    }
    closedir(dir);
    return 0;
}

/* ---------- one image ---------- */

/* The letter as the network sees it. Returns 0, or -1 if unusable. */
static int prepare_image(const char *path, int keep_gray, double *out)
{
    SDL_Surface *img = IMG_Load(path);
    SDL_Surface *bw;
    int ret;

    if (img == NULL)
        return -1;
    if (keep_gray)
    {
        ret = letter_prepare(img, out);
        SDL_FreeSurface(img);
        return ret;
    }
    bw = preprocess_binarize(img);
    SDL_FreeSurface(img);
    if (bw == NULL)
        return -1;
    ret = letter_prepare(bw, out);
    SDL_FreeSurface(bw);
    return ret;
}

/* Keeps at most `max` of the images, chosen at random (0 = keep all). */
static void limit_images(Paths *list, int max)
{
    if (max <= 0 || list->count <= max)
        return;
    for (int i = list->count - 1; i > 0; i--)
    {
        int j = rand() % (i + 1);
        char *tmp = list->items[i];

        list->items[i] = list->items[j];
        list->items[j] = tmp;
    }
    for (int i = max; i < list->count; i++)
        free(list->items[i]);
    list->count = max;
}

int main(int argc, char **argv)
{
    const char *output = NULL;
    const char *input = NULL;
    const char *base = NULL;
    int variants = 1;
    int max_per_letter = 0; /* 0 = no limit */
    int keep_gray = 0;
    unsigned int seed = 1;
    char root[PATH_BUF];
    Dataset *set;
    int per_letter[DATASET_CLASSES] = { 0 };
    int skipped = 0;
    int missing = 0;

    for (int i = 1; i < argc; i++)
    {
        if (strcmp(argv[i], "-n") == 0 && i + 1 < argc)
            variants = atoi(argv[++i]);
        else if (strcmp(argv[i], "-m") == 0 && i + 1 < argc)
            max_per_letter = atoi(argv[++i]);
        else if (strcmp(argv[i], "-s") == 0 && i + 1 < argc)
            seed = (unsigned int)atoi(argv[++i]);
        else if (strcmp(argv[i], "-a") == 0 && i + 1 < argc)
            base = argv[++i];
        else if (strcmp(argv[i], "-g") == 0)
            keep_gray = 1;
        else if (output == NULL)
            output = argv[i];
        else
            input = argv[i];
    }
    if (output == NULL || input == NULL || variants < 1)
    {
        usage(argv[0]);
        return 1;
    }
    if (!find_root(input, 3, root, sizeof(root)))
    {
        fprintf(stderr, "No letter folder (CA, CB, ... CZ) in %s\n", input);
        usage(argv[0]);
        return 1;
    }
    if ((IMG_Init(IMG_INIT_PNG | IMG_INIT_JPG) & IMG_INIT_PNG) == 0)
    {
        fprintf(stderr, "IMG_Init: %s\n", IMG_GetError());
        return 1;
    }

    srand(seed);
    set = base != NULL ? dataset_load(base) : dataset_create(LETTER_PIXELS);
    if (set == NULL || set->size != LETTER_PIXELS)
    {
        fprintf(stderr, "Cannot use %s as a starting dataset\n",
                base != NULL ? base : "(new)");
        dataset_free(set);
        IMG_Quit();
        return 1;
    }

    for (int k = 0; k < DATASET_CLASSES; k++)
    {
        char folder[PATH_BUF];
        Paths images = { NULL, 0, 0 };

        if (!letter_folder(root, k, folder, sizeof(folder)))
        {
            missing++;
            continue;
        }
        collect_images(folder, &images);
        limit_images(&images, max_per_letter);
        for (int i = 0; i < images.count; i++)
        {
            double plain[LETTER_PIXELS];
            double variant[LETTER_PIXELS];

            if (prepare_image(images.items[i], keep_gray, plain) != 0)
            {
                skipped++;
                continue;
            }
            dataset_add(set, k, plain);
            per_letter[k]++;
            for (int v = 1; v < variants; v++)
            {
                augment_deform(plain, variant);
                dataset_add(set, k, variant);
                per_letter[k]++;
            }
        }
        if (images.count == 0)
            missing++;
        paths_free(&images);
    }

    if (set->count == 0 || dataset_save(set, output) != 0)
    {
        fprintf(stderr, "Could not build or save %s\n", output);
        dataset_free(set);
        IMG_Quit();
        return 1;
    }
    printf("Read %s\n", root);
    for (int k = 0; k < DATASET_CLASSES; k++)
        printf("%c:%d%s", 'A' + k, per_letter[k],
               k % 9 == 8 || k == DATASET_CLASSES - 1 ? "\n" : "  ");
    if (missing > 0)
        printf("Warning: %d letter(s) without any image, the network "
               "cannot learn them\n", missing);
    if (skipped > 0)
        printf("%d unusable image(s) skipped\n", skipped);
    printf("%u samples written to %s\n", set->count, output);
    dataset_free(set);
    IMG_Quit();
    return 0;
}
