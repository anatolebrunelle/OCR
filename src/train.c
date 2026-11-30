/*
** train.c: trains the neural network on a dataset made by dataset-gen.
**
** Usage: train DATASET WEIGHTS [-e EPOCHS] [-n HIDDEN] [-r RATE] [-s SEED]
**
** 10% of the samples are kept aside (validation): they are never used to
** change the weights, only to measure how well the network generalises.
*/
#include "../include/dataset.h"
#include "../include/nn.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void usage(const char *prog)
{
    fprintf(stderr, "Usage: %s DATASET WEIGHTS [-e EPOCHS] [-n HIDDEN] ", prog);
    fprintf(stderr, "[-r RATE] [-s SEED]\n\n");
    fprintf(stderr, "DATASET  file made by dataset-gen\n");
    fprintf(stderr, "WEIGHTS  file written at the end of the training\n");
    fprintf(stderr, "-e       number of epochs (default 30)\n");
    fprintf(stderr, "-n       hidden neurons (default 128)\n");
    fprintf(stderr, "-r       learning rate (default 0.05)\n");
    fprintf(stderr, "-s       seed of the random generator (default 1)\n");
}

/* Fisher-Yates shuffle of the first count values of order. */
static void shuffle(unsigned int *order, unsigned int count)
{
    for (unsigned int i = count; i > 1; i--)
    {
        unsigned int j = (unsigned int)rand() % i;
        unsigned int tmp = order[i - 1];

        order[i - 1] = order[j];
        order[j] = tmp;
    }
}

/* Percentage of the samples order[from..to-1] that are well recognised. */
static double accuracy(Net *net, const Dataset *set, const unsigned int *order,
                       unsigned int from, unsigned int to, double *input)
{
    unsigned int good = 0;

    for (unsigned int i = from; i < to; i++)
    {
        dataset_get(set, order[i], input);
        if (nn_predict(net, input) == set->labels[order[i]])
            good++;
    }
    return to > from ? 100.0 * good / (to - from) : 0.0;
}

/* One pass over the training samples. Returns the mean loss. */
static double train_epoch(Net *net, const Dataset *set, unsigned int *order,
                          unsigned int count, double rate, double *input,
                          double *target)
{
    double loss = 0.0;

    shuffle(order, count);
    for (unsigned int i = 0; i < count; i++)
    {
        memset(target, 0, DATASET_CLASSES * sizeof(double));
        target[set->labels[order[i]]] = 1.0;
        dataset_get(set, order[i], input);
        loss += nn_train_step(net, input, target, rate);
    }
    return loss / count;
}

static int run(const char *data_path, const char *weights_path, int epochs,
               int hidden, double rate, unsigned int seed)
{
    Dataset *set = dataset_load(data_path);
    Net *net = NULL;
    unsigned int *order = NULL;
    double *input = NULL;
    double target[DATASET_CLASSES];
    unsigned int train_count;
    int ret = 1;

    if (set == NULL)
        fprintf(stderr, "Cannot read dataset %s\n", data_path);
    else
    {
        order = malloc(set->count * sizeof(unsigned int));
        input = malloc(set->size * sizeof(double));
        net = nn_create((int)set->size, hidden, DATASET_CLASSES, seed);
    }
    if (net == NULL || order == NULL || input == NULL)
        goto end;
    srand(seed);
    for (unsigned int i = 0; i < set->count; i++)
        order[i] = i;
    shuffle(order, set->count); /* random split between train and validation */
    train_count = set->count - set->count / 10;
    printf("%u samples: %u for training, %u for validation\n", set->count,
           train_count, set->count - train_count);
    for (int e = 1; e <= epochs; e++)
    {
        double loss = train_epoch(net, set, order, train_count, rate, input,
                                  target);
        double valid = accuracy(net, set, order, train_count, set->count,
                                input);

        printf("epoch %3d/%d  loss %.4f  validation %.1f%%\n", e, epochs,
               loss, valid);
    }
    if (nn_save(net, weights_path) != 0)
        fprintf(stderr, "Cannot write %s\n", weights_path);
    else
    {
        printf("weights saved in %s\n", weights_path);
        ret = 0;
    }
end:
    nn_free(net);
    free(order);
    free(input);
    dataset_free(set);
    return ret;
}

int main(int argc, char **argv)
{
    const char *files[2] = { NULL, NULL };
    int nfiles = 0;
    int epochs = 30;
    int hidden = 128;
    double rate = 0.05;
    unsigned int seed = 1;

    for (int i = 1; i < argc; i++)
    {
        if (strcmp(argv[i], "-e") == 0 && i + 1 < argc)
            epochs = atoi(argv[++i]);
        else if (strcmp(argv[i], "-n") == 0 && i + 1 < argc)
            hidden = atoi(argv[++i]);
        else if (strcmp(argv[i], "-r") == 0 && i + 1 < argc)
            rate = atof(argv[++i]);
        else if (strcmp(argv[i], "-s") == 0 && i + 1 < argc)
            seed = (unsigned int)atoi(argv[++i]);
        else if (nfiles < 2)
            files[nfiles++] = argv[i];
        else
            nfiles = 3;
    }
    if (nfiles != 2 || epochs < 1 || hidden < 1 || rate <= 0.0)
    {
        usage(argv[0]);
        return 1;
    }
    return run(files[0], files[1], epochs, hidden, rate, seed);
}
