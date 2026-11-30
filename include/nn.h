#ifndef NN_H
#define NN_H

/*
** Multilayer perceptron with one hidden layer.
** Hidden layer: sigmoid. Output layer: softmax (one probability per class).
** Training: online gradient descent with cross-entropy loss.
** Weights are stored row by row: w1[j * n_in + i] links input i to hidden
** neuron j, w2[k * n_hid + j] links hidden neuron j to output k.
*/
typedef struct
{
    int n_in;
    int n_hid;
    int n_out;
    double *w1;
    double *b1;
    double *w2;
    double *b2;
    double *hid; /* activations of the last forward pass */
    double *out; /* probabilities of the last forward pass */
    double *dhid; /* scratch buffer for backpropagation */
} Net;

/* Creates a network with random weights (Xavier). NULL on failure. */
Net *nn_create(int n_in, int n_hid, int n_out, unsigned int seed);

void nn_free(Net *net);

/*
** Forward pass. Returns net->out (n_out probabilities summing to 1).
** The array is owned by the network and overwritten by the next call.
*/
const double *nn_forward(Net *net, const double *input);

/* Index of the most probable class for this input. */
int nn_predict(Net *net, const double *input);

/*
** One gradient descent step on one example. target holds n_out values
** (one-hot for classification). Returns the cross-entropy loss before
** the update.
*/
double nn_train_step(Net *net, const double *input, const double *target,
                     double rate);

/* Saves / loads the weights in a binary file. 0 on success, -1 on error. */
int nn_save(const Net *net, const char *path);

/* Returns a new network read from path, or NULL on error. */
Net *nn_load(const char *path);

#endif
