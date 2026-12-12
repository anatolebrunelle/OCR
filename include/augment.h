#ifndef AUGMENT_H
#define AUGMENT_H

#include "letter_prep.h"

/*
** Makes a variant of a normalised letter (LETTER_PIXELS values in [0, 1]):
** a small rotation, scaling and shift around the centre, a change of stroke
** thickness and sometimes a little noise. Mimics the variations met on real
** pictures. Uses rand(): call srand() first to get the same variants again.
*/
void augment_deform(const double *in, double *out);

#endif
