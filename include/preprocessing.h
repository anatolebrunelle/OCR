#ifndef PREPROCESSING_H
#define PREPROCESSING_H

#include <SDL2/SDL.h>

SDL_Surface *preprocess_grayscale(const SDL_Surface *input);
SDL_Surface *preprocess_binarize(const SDL_Surface *input);
SDL_Surface *preprocess_rotate(const SDL_Surface *input, double degrees);

SDL_Surface *preprocess_contrast(const SDL_Surface *input);
SDL_Surface *preprocess_denoise(const SDL_Surface *input);
SDL_Surface *preprocess_clean(const SDL_Surface *input);
SDL_Surface *preprocess_prepare_word(const SDL_Surface *input);
int preprocess_find_angle(const SDL_Surface *input, double *angle);

#endif
