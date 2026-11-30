#include "../include/nn.h"

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#define NN_MAGIC 0x4E4E3031u /* "NN01" */

static double sigmoid(double value)
{
    return 1.0 / (1.0 + exp(-value));
}

static double rand_range(double limit)
{
    double unit = rand() / ((double)RAND_MAX + 1.0);

    return (2.0 * unit - 1.0) * limit;
}

void nn_free(Net *net)
{
    if (net == NULL)
        return;
    free(net->w1);
    free(net->b1);
    free(net->w2);
    free(net->b2);
    free(net->hid);
    free(net->out);
    free(net->dhid);
    free(net);
}

static Net *nn_alloc(int n_in, int n_hid, int n_out)
{
    Net *net;

    if (n_in <= 0 || n_hid <= 0 || n_out <= 0)
        return NULL;
    net = calloc(1, sizeof(Net));
    if (net == NULL)
        return NULL;
    net->n_in = n_in;
    net->n_hid = n_hid;
    net->n_out = n_out;
    net->w1 = calloc((size_t)n_hid * (size_t)n_in, sizeof(double));
    net->b1 = calloc((size_t)n_hid, sizeof(double));
    net->w2 = calloc((size_t)n_out * (size_t)n_hid, sizeof(double));
    net->b2 = calloc((size_t)n_out, sizeof(double));
    net->hid = calloc((size_t)n_hid, sizeof(double));
    net->out = calloc((size_t)n_out, sizeof(double));
    net->dhid = calloc((size_t)n_hid, sizeof(double));
    if (!net->w1 || !net->b1 || !net->w2 || !net->b2 || !net->hid
        || !net->out || !net->dhid)
    {
        nn_free(net);
        return NULL;
    }
    return net;
}

Net *nn_create(int n_in, int n_hid, int n_out, unsigned int seed)
{
    Net *net = nn_alloc(n_in, n_hid, n_out);
    double limit1 = sqrt(6.0 / (double)(n_in + n_hid));
    double limit2 = sqrt(6.0 / (double)(n_hid + n_out));

    if (net == NULL)
        return NULL;
    srand(seed);
    for (int i = 0; i < n_hid * n_in; i++)
        net->w1[i] = rand_range(limit1);
    for (int i = 0; i < n_out * n_hid; i++)
        net->w2[i] = rand_range(limit2);
    return net;
}

const double *nn_forward(Net *net, const double *input)
{
    double max = -INFINITY;
    double total = 0.0;

    for (int j = 0; j < net->n_hid; j++)
    {
        double sum = net->b1[j];

        for (int i = 0; i < net->n_in; i++)
            sum += net->w1[j * net->n_in + i] * input[i];
        net->hid[j] = sigmoid(sum);
    }
    for (int k = 0; k < net->n_out; k++)
    {
        double sum = net->b2[k];

        for (int j = 0; j < net->n_hid; j++)
            sum += net->w2[k * net->n_hid + j] * net->hid[j];
        net->out[k] = sum;
        if (sum > max)
            max = sum;
    }
    /* softmax: subtracting the maximum avoids overflows in exp() */
    for (int k = 0; k < net->n_out; k++)
    {
        net->out[k] = exp(net->out[k] - max);
        total += net->out[k];
    }
    for (int k = 0; k < net->n_out; k++)
        net->out[k] /= total;
    return net->out;
}

int nn_predict(Net *net, const double *input)
{
    const double *out = nn_forward(net, input);
    int best = 0;

    for (int k = 1; k < net->n_out; k++)
        if (out[k] > out[best])
            best = k;
    return best;
}

double nn_train_step(Net *net, const double *input, const double *target,
                     double rate)
{
    double loss = 0.0;

    nn_forward(net, input);
    for (int k = 0; k < net->n_out; k++)
        if (target[k] > 0.0)
            loss -= target[k] * log(net->out[k] + 1e-12);

    /* hidden error, computed before the output weights change */
    for (int j = 0; j < net->n_hid; j++)
    {
        double sum = 0.0;

        for (int k = 0; k < net->n_out; k++)
            sum += (net->out[k] - target[k]) * net->w2[k * net->n_hid + j];
        net->dhid[j] = sum * net->hid[j] * (1.0 - net->hid[j]);
    }
    for (int k = 0; k < net->n_out; k++)
    {
        double delta = net->out[k] - target[k];

        for (int j = 0; j < net->n_hid; j++)
            net->w2[k * net->n_hid + j] -= rate * delta * net->hid[j];
        net->b2[k] -= rate * delta;
    }
    for (int j = 0; j < net->n_hid; j++)
    {
        for (int i = 0; i < net->n_in; i++)
            net->w1[j * net->n_in + i] -= rate * net->dhid[j] * input[i];
        net->b1[j] -= rate * net->dhid[j];
    }
    return loss;
}

static int write_doubles(FILE *file, const double *data, size_t count)
{
    for (size_t i = 0; i < count; i++)
    {
        float value = (float)data[i];

        if (fwrite(&value, sizeof(value), 1, file) != 1)
            return -1;
    }
    return 0;
}

static int read_doubles(FILE *file, double *data, size_t count)
{
    for (size_t i = 0; i < count; i++)
    {
        float value;

        if (fread(&value, sizeof(value), 1, file) != 1)
            return -1;
        data[i] = value;
    }
    return 0;
}

int nn_save(const Net *net, const char *path)
{
    FILE *file = fopen(path, "wb");
    uint32_t head[4] = { NN_MAGIC, (uint32_t)net->n_in, (uint32_t)net->n_hid,
                         (uint32_t)net->n_out };
    int ret = -1;

    if (file == NULL)
        return -1;
    if (fwrite(head, sizeof(head[0]), 4, file) == 4
        && write_doubles(file, net->w1, (size_t)net->n_hid * net->n_in) == 0
        && write_doubles(file, net->b1, (size_t)net->n_hid) == 0
        && write_doubles(file, net->w2, (size_t)net->n_out * net->n_hid) == 0
        && write_doubles(file, net->b2, (size_t)net->n_out) == 0)
        ret = 0;
    if (fclose(file) != 0)
        ret = -1;
    return ret;
}

Net *nn_load(const char *path)
{
    FILE *file = fopen(path, "rb");
    uint32_t head[4];
    Net *net = NULL;

    if (file == NULL)
        return NULL;
    if (fread(head, sizeof(head[0]), 4, file) == 4 && head[0] == NN_MAGIC
        && head[1] > 0 && head[2] > 0 && head[3] > 0
        && head[1] < 100000 && head[2] < 100000 && head[3] < 100000)
        net = nn_alloc((int)head[1], (int)head[2], (int)head[3]);
    if (net != NULL
        && (read_doubles(file, net->w1, (size_t)net->n_hid * net->n_in)
            || read_doubles(file, net->b1, (size_t)net->n_hid)
            || read_doubles(file, net->w2, (size_t)net->n_out * net->n_hid)
            || read_doubles(file, net->b2, (size_t)net->n_out)))
    {
        nn_free(net);
        net = NULL;
    }
    fclose(file);
    return net;
}
