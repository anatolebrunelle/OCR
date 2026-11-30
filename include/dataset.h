#ifndef DATASET_H
#define DATASET_H

/*
** A set of labelled letter images for the neural network.
** Each sample is `size` pixels (LETTER_PIXELS) stored as bytes (0..255);
** its label is the letter index: 0 = 'A', ..., 25 = 'Z'.
** File format: "DS01", count, size (3 x uint32), then the count labels,
** then count * size pixel bytes.
*/
#define DATASET_CLASSES 26

typedef struct
{
    unsigned int count;
    unsigned int size;
    unsigned int capacity;
    unsigned char *labels;
    unsigned char *pixels;
} Dataset;

/* Empty dataset of samples of `size` pixels. NULL on failure. */
Dataset *dataset_create(unsigned int size);

void dataset_free(Dataset *set);

/* Adds one sample (values in [0, 1], `size` of them). 0 or -1. */
int dataset_add(Dataset *set, int label, const double *input);

/* Copies sample i in out as values in [0, 1]. */
void dataset_get(const Dataset *set, unsigned int i, double *out);

int dataset_save(const Dataset *set, const char *path);

/* NULL if the file is missing or invalid. */
Dataset *dataset_load(const char *path);

#endif
