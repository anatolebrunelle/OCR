#include "../include/dataset.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#define DATASET_MAGIC 0x44533031u /* "DS01" */

Dataset *dataset_create(unsigned int size)
{
    Dataset *set = calloc(1, sizeof(Dataset));

    if (set == NULL || size == 0)
    {
        free(set);
        return NULL;
    }
    set->size = size;
    return set;
}

void dataset_free(Dataset *set)
{
    if (set == NULL)
        return;
    free(set->labels);
    free(set->pixels);
    free(set);
}

static int grow(Dataset *set)
{
    unsigned int capacity = set->capacity == 0 ? 1024 : set->capacity * 2;
    unsigned char *labels = realloc(set->labels, capacity);
    unsigned char *pixels = realloc(set->pixels, (size_t)capacity * set->size);

    if (labels != NULL)
        set->labels = labels;
    if (pixels != NULL)
        set->pixels = pixels;
    if (labels == NULL || pixels == NULL)
        return -1;
    set->capacity = capacity;
    return 0;
}

int dataset_add(Dataset *set, int label, const double *input)
{
    unsigned char *dst;

    if (label < 0 || label >= DATASET_CLASSES)
        return -1;
    if (set->count == set->capacity && grow(set) != 0)
        return -1;
    dst = set->pixels + (size_t)set->count * set->size;
    for (unsigned int i = 0; i < set->size; i++)
    {
        double value = input[i] < 0.0 ? 0.0 : input[i];

        dst[i] = (unsigned char)((value > 1.0 ? 1.0 : value) * 255.0 + 0.5);
    }
    set->labels[set->count++] = (unsigned char)label;
    return 0;
}

void dataset_get(const Dataset *set, unsigned int i, double *out)
{
    const unsigned char *src = set->pixels + (size_t)i * set->size;

    for (unsigned int k = 0; k < set->size; k++)
        out[k] = src[k] / 255.0;
}

int dataset_save(const Dataset *set, const char *path)
{
    FILE *file = fopen(path, "wb");
    uint32_t head[3] = { DATASET_MAGIC, set->count, set->size };
    int ret = -1;

    if (file == NULL)
        return -1;
    if (fwrite(head, sizeof(head[0]), 3, file) == 3
        && fwrite(set->labels, 1, set->count, file) == set->count
        && fwrite(set->pixels, set->size, set->count, file) == set->count)
        ret = 0;
    if (fclose(file) != 0)
        ret = -1;
    return ret;
}

Dataset *dataset_load(const char *path)
{
    FILE *file = fopen(path, "rb");
    uint32_t head[3];
    Dataset *set = NULL;

    if (file == NULL)
        return NULL;
    if (fread(head, sizeof(head[0]), 3, file) == 3 && head[0] == DATASET_MAGIC
        && head[1] > 0 && head[1] < 10000000 && head[2] > 0
        && head[2] < 100000)
        set = dataset_create(head[2]);
    if (set != NULL)
    {
        set->labels = malloc(head[1]);
        set->pixels = malloc((size_t)head[1] * head[2]);
        set->count = head[1];
        set->capacity = head[1];
        if (set->labels == NULL || set->pixels == NULL
            || fread(set->labels, 1, head[1], file) != head[1]
            || fread(set->pixels, head[2], head[1], file) != head[1])
        {
            dataset_free(set);
            set = NULL;
        }
    }
    fclose(file);
    return set;
}
