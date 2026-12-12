/* Random deformations of a normalised letter, shared by the two ways of
** building the training set (dataset_gen.c and dataset_import.c). */

#include "../include/augment.h"

#include <math.h>
#include <stdlib.h>

static double unif(double low, double high)
{
    return low + (high - low) * (rand() / ((double)RAND_MAX + 1.0));
}

static double bilinear(const double *img, double x, double y)
{
    int x0 = (int)floor(x);
    int y0 = (int)floor(y);
    double fx = x - x0;
    double fy = y - y0;
    double value = 0.0;

    for (int j = 0; j < 2; j++)
        for (int i = 0; i < 2; i++)
        {
            int px = x0 + i;
            int py = y0 + j;
            double weight = (i ? fx : 1.0 - fx) * (j ? fy : 1.0 - fy);

            if (px >= 0 && py >= 0 && px < LETTER_SIZE && py < LETTER_SIZE)
                value += weight * img[py * LETTER_SIZE + px];
        }
    return value;
}

void augment_deform(const double *in, double *out)
{
    double angle = unif(-0.14, 0.14); /* about +-8 degrees */
    double scale = unif(0.88, 1.08);
    double dx = unif(-1.5, 1.5);
    double dy = unif(-1.5, 1.5);
    double gamma = unif(0.7, 1.4);
    double noise = rand() % 10 < 3 ? unif(0.02, 0.12) : 0.0;
    double centre = (LETTER_SIZE - 1) / 2.0;

    for (int y = 0; y < LETTER_SIZE; y++)
        for (int x = 0; x < LETTER_SIZE; x++)
        {
            double ox = x - centre - dx;
            double oy = y - centre - dy;
            double sx = (cos(angle) * ox + sin(angle) * oy) / scale + centre;
            double sy = (-sin(angle) * ox + cos(angle) * oy) / scale + centre;
            double value = pow(bilinear(in, sx, sy), gamma)
                           + unif(-noise, noise);

            out[y * LETTER_SIZE + x] = value < 0.0 ? 0.0
                                       : (value > 1.0 ? 1.0 : value);
        }
}
