#ifndef LETTER_PREP_H
#define LETTER_PREP_H

#include <SDL2/SDL.h>

#define LETTER_SIZE 28 /* side of the normalised image, in pixels */
#define LETTER_PIXELS (LETTER_SIZE * LETTER_SIZE)

/*
** Turns the image of one letter (any size, any margin) into the input
** vector of the neural network: LETTER_PIXELS values in [0, 1], ink = 1,
** background = 0, row by row.
**
** Steps: grayscale, ink polarity, crop on the ink, scaling to fit a
** 20x20 box without changing the aspect ratio, centring in 28x28.
** The same function must be used to build the training set and to
** recognise the letters of a real image.
**
** Returns 0 on success, -1 if the image is unusable or has no ink.
*/
int letter_prepare(const SDL_Surface *letter, double *out);

/* Same as letter_prepare() on a PNG file. */
int letter_load(const char *path, double *out);

/* Prints the vector as LETTER_SIZE lines of text (debugging). */
void letter_print(const double *in);

#endif
