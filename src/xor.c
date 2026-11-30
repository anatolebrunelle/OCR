#include <stdio.h>

#include "nn.h"

/*
** Proof of concept: learns XNOR = (NOT A AND NOT B) OR (A AND B)
** with the generic network of nn.c (2 inputs, 4 hidden, 2 classes).
** Class 1 means "true", class 0 means "false".
*/
int main(void)
{
    const double inputs[4][2] = { { 0, 0 }, { 0, 1 }, { 1, 0 }, { 1, 1 } };
    const int expected[4] = { 1, 0, 0, 1 };
    Net *net = nn_create(2, 4, 2, 42);

    if (net == NULL)
        return 1;
    for (int epoch = 0; epoch < 10000; epoch++)
    {
        for (int i = 0; i < 4; i++)
        {
            double target[2] = { 0, 0 };

            target[expected[i]] = 1;
            nn_train_step(net, inputs[i], target, 0.5);
        }
    }
    for (int i = 0; i < 4; i++)
    {
        const double *out = nn_forward(net, inputs[i]);

        printf("%.0f XNOR %.0f = %.4f (expected %d)\n", inputs[i][0],
               inputs[i][1], out[1], expected[i]);
    }
    nn_free(net);
    return 0;
}
