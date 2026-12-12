#include "../include/preprocessing.h"

#include <math.h>
#include <stdint.h>
#include <stdlib.h>

static SDL_Surface *copy_rgba(const SDL_Surface *input)
{
    if (!input || input->w <= 0 || input->h <= 0)
        return NULL;
    return SDL_ConvertSurfaceFormat((SDL_Surface *)input,
                                    SDL_PIXELFORMAT_RGBA32, 0);
}

static Uint32 get_pixel(const SDL_Surface *surface, int x, int y)
{
    const Uint8 *row = (const Uint8 *)surface->pixels + y * surface->pitch;
    return ((const Uint32 *)row)[x];
}

static void set_pixel(SDL_Surface *surface, int x, int y, Uint32 value)
{
    Uint8 *row = (Uint8 *)surface->pixels + y * surface->pitch;
    ((Uint32 *)row)[x] = value;
}

static Uint8 luminance(Uint8 r, Uint8 g, Uint8 b)
{
    return (Uint8)((299u * r + 587u * g + 114u * b + 500u) / 1000u);
}

SDL_Surface *preprocess_grayscale(const SDL_Surface *input)
{
    SDL_Surface *output = copy_rgba(input);
    if (!output)
        return NULL;
    if (SDL_MUSTLOCK(output) && SDL_LockSurface(output) != 0)
    {
        SDL_FreeSurface(output);
        return NULL;
    }
    for (int y = 0; y < output->h; y++)
        for (int x = 0; x < output->w; x++)
        {
            Uint8 r, g, b, a;
            SDL_GetRGBA(get_pixel(output, x, y), output->format,
                        &r, &g, &b, &a);
            Uint8 gray = luminance(r, g, b);
            gray = (Uint8)((gray * a + 255u * (255u - a)) / 255u);
            set_pixel(output, x, y, SDL_MapRGBA(output->format,
                                                gray, gray, gray, 255));
        }
    if (SDL_MUSTLOCK(output))
        SDL_UnlockSurface(output);
    return output;
}

SDL_Surface *preprocess_binarize(const SDL_Surface *input)
{
    SDL_Surface *output = preprocess_grayscale(input);
    if (!output)
        return NULL;
    if (SDL_MUSTLOCK(output) && SDL_LockSurface(output) != 0)
    {
        SDL_FreeSurface(output);
        return NULL;
    }

    uint64_t histogram[256] = { 0 };
    uint64_t sum = 0;
    for (int y = 0; y < output->h; y++)
        for (int x = 0; x < output->w; x++)
        {
            Uint8 r, g, b;
            SDL_GetRGB(get_pixel(output, x, y), output->format, &r, &g, &b);
            histogram[r]++;
            sum += r;
        }

    uint64_t total = (uint64_t)output->w * (uint64_t)output->h;
    uint64_t weight = 0, partial_sum = 0;
    double best = -1.0;
    int threshold = 127;
    for (int t = 0; t < 256; t++)
    {
        weight += histogram[t];
        partial_sum += (uint64_t)t * histogram[t];
        if (weight == 0 || weight == total)
            continue;
        double left = (double)partial_sum / (double)weight;
        double right = (double)(sum - partial_sum) / (total - weight);
        double delta = left - right;
        double score = (double)weight * (double)(total - weight)
                       * delta * delta;
        if (score > best)
        {
            best = score;
            threshold = t;
        }
    }

    for (int y = 0; y < output->h; y++)
        for (int x = 0; x < output->w; x++)
        {
            Uint8 r, g, b;
            SDL_GetRGB(get_pixel(output, x, y), output->format, &r, &g, &b);
            Uint8 value = r <= threshold ? 0 : 255;
            set_pixel(output, x, y, SDL_MapRGB(output->format,
                                               value, value, value));
        }
    if (SDL_MUSTLOCK(output))
        SDL_UnlockSurface(output);
    return output;
}

SDL_Surface *preprocess_rotate(const SDL_Surface *input, double degrees)
{
    if (!isfinite(degrees))
        return NULL;
    SDL_Surface *source = copy_rgba(input);
    if (!source)
        return NULL;

    double radians = remainder(degrees, 360.0) * acos(-1.0) / 180.0;
    double cs = cos(radians), sn = sin(radians);
    double width = fabs(cs) * source->w + fabs(sn) * source->h;
    double height = fabs(sn) * source->w + fabs(cs) * source->h;
    if (width > 100000 || height > 100000)
    {
        SDL_FreeSurface(source);
        return NULL;
    }
    int out_w = (int)ceil(width - 1e-9);
    int out_h = (int)ceil(height - 1e-9);
    SDL_Surface *output = SDL_CreateRGBSurfaceWithFormat(
        0, out_w, out_h, 32, SDL_PIXELFORMAT_RGBA32);
    if (!output)
    {
        SDL_FreeSurface(source);
        return NULL;
    }
    SDL_FillRect(output, NULL, SDL_MapRGB(output->format, 255, 255, 255));

    if ((SDL_MUSTLOCK(source) && SDL_LockSurface(source) != 0)
        || (SDL_MUSTLOCK(output) && SDL_LockSurface(output) != 0))
    {
        if (SDL_MUSTLOCK(source) && source->locked)
            SDL_UnlockSurface(source);
        SDL_FreeSurface(source);
        SDL_FreeSurface(output);
        return NULL;
    }

    double source_cx = (source->w - 1) / 2.0;
    double source_cy = (source->h - 1) / 2.0;
    double output_cx = (out_w - 1) / 2.0;
    double output_cy = (out_h - 1) / 2.0;
    for (int y = 0; y < out_h; y++)
        for (int x = 0; x < out_w; x++)
        {
            double dx = x - output_cx, dy = y - output_cy;
            double sx = cs * dx - sn * dy + source_cx;
            double sy = sn * dx + cs * dy + source_cy;
            int ix = (int)floor(sx + 0.5);
            int iy = (int)floor(sy + 0.5);
            if (ix < 0 || iy < 0 || ix >= source->w || iy >= source->h)
                continue;
            Uint8 r, g, b, a;
            SDL_GetRGBA(get_pixel(source, ix, iy), source->format,
                        &r, &g, &b, &a);
            r = (Uint8)((r * a + 255u * (255u - a)) / 255u);
            g = (Uint8)((g * a + 255u * (255u - a)) / 255u);
            b = (Uint8)((b * a + 255u * (255u - a)) / 255u);
            set_pixel(output, x, y, SDL_MapRGB(output->format, r, g, b));
        }
    if (SDL_MUSTLOCK(output))
        SDL_UnlockSurface(output);
    if (SDL_MUSTLOCK(source))
        SDL_UnlockSurface(source);
    SDL_FreeSurface(source);
    return output;
}

SDL_Surface *preprocess_contrast(const SDL_Surface *input)
{
    SDL_Surface *output = preprocess_grayscale(input);
    if (!output)
        return NULL;

    size_t histogram[256] = { 0 };
    for (int y = 0; y < output->h; y++)
        for (int x = 0; x < output->w; x++)
        {
            Uint8 r, g, b;
            SDL_GetRGB(get_pixel(output, x, y), output->format, &r, &g, &b);
            histogram[r]++;
        }

    size_t limit = (size_t)output->w * output->h / 200;
    size_t count = 0;
    int low = 0;
    int high = 255;
    while (low < 255 && count + histogram[low] <= limit)
        count += histogram[low++];
    count = 0;
    while (high > 0 && count + histogram[high] <= limit)
        count += histogram[high--];
    if (high <= low)
        return output;

    for (int y = 0; y < output->h; y++)
        for (int x = 0; x < output->w; x++)
        {
            Uint8 r, g, b;
            SDL_GetRGB(get_pixel(output, x, y), output->format, &r, &g, &b);
            int value = ((int)r - low) * 255 / (high - low);
            if (value < 0)
                value = 0;
            if (value > 255)
                value = 255;
            set_pixel(output, x, y, SDL_MapRGB(output->format,
                value, value, value));
        }
    return output;
}

SDL_Surface *preprocess_denoise(const SDL_Surface *input)
{
    SDL_Surface *source = preprocess_grayscale(input);
    if (!source)
        return NULL;
    SDL_Surface *output = copy_rgba(source);
    if (!output)
    {
        SDL_FreeSurface(source);
        return NULL;
    }

    for (int y = 0; y < source->h; y++)
        for (int x = 0; x < source->w; x++)
        {
            Uint8 r, g, b;
            SDL_GetRGB(get_pixel(source, x, y), source->format, &r, &g, &b);
            int values[9];
            int count = 0;
            for (int dy = -1; dy <= 1; dy++)
                for (int dx = -1; dx <= 1; dx++)
                {
                    int px = x + dx;
                    int py = y + dy;
                    if (px < 0 || py < 0 || px >= source->w
                        || py >= source->h)
                        continue;
                    Uint8 nr, ng, nb;
                    SDL_GetRGB(get_pixel(source, px, py), source->format,
                        &nr, &ng, &nb);
                    int i = count;
                    while (i > 0 && values[i - 1] > nr)
                    {
                        values[i] = values[i - 1];
                        i--;
                    }
                    values[i] = nr;
                    count++;
                }
            int value = r;
            int median = values[count / 2];
            int support = 0;
            for (int i = 0; i < count; i++)
                if ((value < median - 20 && values[i] < median - 20)
                    || (value > median + 20 && values[i] > median + 20))
                    support++;
            if (support < 3 && abs(value - median) > 20)
                value = median;
            set_pixel(output, x, y, SDL_MapRGB(output->format,
                value, value, value));
        }
    SDL_FreeSurface(source);
    return output;
}

static int filter_components(SDL_Surface *image, size_t minimum,
    size_t maximum, double *moments)
{
    size_t total = (size_t)image->w * image->h;
    if (total > SIZE_MAX / sizeof(size_t))
        return -1;
    unsigned char *seen = calloc(total, 1);
    size_t *queue = malloc(total * sizeof(size_t));
    if (!seen || !queue)
    {
        free(seen);
        free(queue);
        return -1;
    }
    for (size_t start = 0; start < total; start++)
    {
        if (seen[start])
            continue;
        seen[start] = 1;
        int x = start % image->w;
        int y = start / image->w;
        Uint8 r, g, b;
        SDL_GetRGB(get_pixel(image, x, y), image->format, &r, &g, &b);
        if (r != 0)
            continue;
        double sum_x = 0;
        double sum_y = 0;
        double sum_xx = 0;
        double sum_yy = 0;
        double sum_xy = 0;
        size_t head = 0;
        size_t tail = 1;
        queue[0] = start;
        while (head < tail)
        {
            size_t current = queue[head++];
            x = current % image->w;
            y = current / image->w;
            sum_x += x;
            sum_y += y;
            sum_xx += (double)x * x;
            sum_yy += (double)y * y;
            sum_xy += (double)x * y;
            for (int dy = -1; dy <= 1; dy++)
                for (int dx = -1; dx <= 1; dx++)
                {
                    int px = x + dx;
                    int py = y + dy;
                    if (px < 0 || py < 0 || px >= image->w || py >= image->h)
                        continue;
                    size_t next = (size_t)py * image->w + px;
                    if (seen[next])
                        continue;
                    seen[next] = 1;
                    SDL_GetRGB(get_pixel(image, px, py), image->format,
                        &r, &g, &b);
                    if (r == 0)
                        queue[tail++] = next;
                }
        }
        if (tail < minimum || tail > maximum)
            for (size_t i = 0; i < tail; i++)
                set_pixel(image, queue[i] % image->w, queue[i] / image->w,
                    SDL_MapRGB(image->format, 255, 255, 255));
        else if (moments)
        {
            double xx = (sum_xx - sum_x * sum_x / tail) / tail;
            double yy = (sum_yy - sum_y * sum_y / tail) / tail;
            double xy = (sum_xy - sum_x * sum_y / tail) / tail;
            double spread = xx + yy;
            if (xx * yy - xy * xy < 0.02 * spread * spread)
                continue;
            moments[0] += yy;
            moments[1] += xx;
            moments[2] += xy;
        }
    }
    free(queue);
    free(seen);
    return 0;
}

static SDL_Surface *repair_lines(SDL_Surface *input)
{
    SDL_Surface *output = copy_rgba(input);
    if (!output)
        return NULL;
    size_t total = (size_t)input->w * input->h;
    unsigned char *mask = calloc(total, 1);
    if (!mask)
    {
        SDL_FreeSurface(output);
        return NULL;
    }
    for (int direction = 0; direction < 2; direction++)
    {
        int length = direction == 0 ? input->w : input->h;
        int lines = direction == 0 ? input->h : input->w;
        for (int line = 0; line < lines; line++)
        {
            int count = 0;
            for (int position = 0; position < length; position++)
            {
                int found = 0;
                for (int offset = -2; offset <= 2; offset++)
                {
                    int neighbor = line + offset;
                    if (neighbor < 0 || neighbor >= lines)
                        continue;
                    int x = direction == 0 ? position : neighbor;
                    int y = direction == 0 ? neighbor : position;
                    Uint8 r, g, b;
                    SDL_GetRGB(get_pixel(input, x, y), input->format,
                        &r, &g, &b);
                    if (r == 0)
                        found = 1;
                }
                count += found;
            }
            if ((double)count < length * 0.9)
                continue;
            for (int offset = -2; offset <= 2; offset++)
            {
                int neighbor = line + offset;
                if (neighbor < 0 || neighbor >= lines)
                    continue;
                for (int position = 0; position < length; position++)
                {
                    int x = direction == 0 ? position : neighbor;
                    int y = direction == 0 ? neighbor : position;
                    mask[(size_t)y * input->w + x] = 1;
                    set_pixel(output, x, y,
                        SDL_MapRGB(output->format, 255, 255, 255));
                }
            }
        }
    }
    if (filter_components(output, 9, total, NULL) != 0)
    {
        free(mask);
        SDL_FreeSurface(output);
        return NULL;
    }
    for (int y = 0; y < input->h; y++)
        for (int x = 0; x < input->w; x++)
            if (mask[(size_t)y * input->w + x])
                set_pixel(output, x, y,
                    SDL_MapRGB(output->format, 0, 0, 0));
    free(mask);
    return output;
}

SDL_Surface *preprocess_clean(const SDL_Surface *input)
{
    SDL_Surface *smooth = preprocess_denoise(input);
    if (!smooth)
        return NULL;
    SDL_Surface *contrast = preprocess_contrast(smooth);
    SDL_FreeSurface(smooth);
    if (!contrast)
        return NULL;
    SDL_Surface *output = preprocess_binarize(contrast);
    SDL_FreeSurface(contrast);
    size_t limit = (size_t)input->w * input->h / 300000;
    if (limit < 2)
        limit = 2;
    if (limit > 8)
        limit = 8;
    if (output && filter_components(output, limit + 1,
        (size_t)output->w * output->h, NULL) != 0)
    {
        SDL_FreeSurface(output);
        return NULL;
    }
    if (output && output->w >= 100 && output->h >= 100)
    {
        SDL_Surface *repaired = repair_lines(output);
        SDL_FreeSurface(output);
        return repaired;
    }
    return output;
}

static double projection_score(const int *xs, const int *ys, size_t count,
    double angle, double *rows, int size)
{
    for (int i = 0; i < size; i++)
        rows[i] = 0;
    double radians = angle * acos(-1.0) / 180.0;
    double cs = cos(radians);
    double sn = sin(radians);
    for (size_t i = 0; i < count; i++)
    {
        double position = -sn * xs[i] + cs * ys[i] + size / 2;
        int row = (int)floor(position);
        double fraction = position - row;
        if (row >= 0 && row + 1 < size)
        {
            rows[row] += 1.0 - fraction;
            rows[row + 1] += fraction;
        }
    }
    double score = 0;
    for (int i = 0; i < size; i++)
        score += rows[i] * rows[i];
    return score;
}

int preprocess_find_angle(const SDL_Surface *input, double *angle)
{
    if (!input || !angle || input->w <= 0 || input->h <= 0)
        return -1;
    SDL_Surface *clean = preprocess_clean(input);
    if (!clean)
        return -1;
    int longest = clean->w > clean->h ? clean->w : clean->h;
    double scale = longest > 700 ? 700.0 / longest : 1.0;
    int width = (int)(clean->w * scale);
    int height = (int)(clean->h * scale);
    if (width < 1)
        width = 1;
    if (height < 1)
        height = 1;
    SDL_Surface *small = SDL_CreateRGBSurfaceWithFormat(0, width, height,
        32, SDL_PIXELFORMAT_RGBA32);
    if (!small)
    {
        SDL_FreeSurface(clean);
        return -1;
    }
    SDL_SetSurfaceBlendMode(clean, SDL_BLENDMODE_NONE);
    if (SDL_BlitScaled(clean, NULL, small, NULL) != 0)
    {
        SDL_FreeSurface(clean);
        SDL_FreeSurface(small);
        return -1;
    }
    SDL_FreeSurface(clean);
    size_t total = (size_t)width * height;
    int *xs = malloc(total * sizeof(int));
    int *ys = malloc(total * sizeof(int));
    int size = 2 * (width + height) + 3;
    double *rows = calloc((size_t)size, sizeof(double));
    if (!xs || !ys || !rows)
    {
        free(xs);
        free(ys);
        free(rows);
        SDL_FreeSurface(small);
        return -1;
    }
    double moments[3] = { 0 };
    SDL_Surface *letters = copy_rgba(small);
    if (!letters || filter_components(letters, 3,
        total / 100 + 1, moments) != 0)
    {
        free(xs);
        free(ys);
        free(rows);
        SDL_FreeSurface(small);
        if (letters)
            SDL_FreeSurface(letters);
        return -1;
    }
    SDL_FreeSurface(letters);
    size_t count = 0;
    for (int y = 0; y < height; y++)
        for (int x = 0; x < width; x++)
        {
            Uint8 r, g, b;
            SDL_GetRGB(get_pixel(small, x, y), small->format, &r, &g, &b);
            if (r < 128)
            {
                xs[count] = x - width / 2;
                ys[count] = y - height / 2;
                count++;
            }
        }
    SDL_FreeSurface(small);
    double best_angle = 0;
    double best_score = projection_score(xs, ys, count, 0, rows, size);
    for (int degree = -90; degree <= 90; degree++)
    {
        double score = projection_score(xs, ys, count, degree, rows, size);
        if (score > best_score)
        {
            best_score = score;
            best_angle = degree;
        }
    }
    double radians = best_angle * acos(-1.0) / 180.0;
    double vertical = cos(2 * radians) * (moments[0] - moments[1])
        - 2 * sin(2 * radians) * moments[2];
    if (vertical < 0)
    {
        if (best_angle > 0)
            best_angle -= 90;
        else
            best_angle += 90;
    }
    double coarse = best_angle;
    best_score = projection_score(xs, ys, count, coarse, rows, size);
    for (int step = -10; step <= 10; step++)
    {
        double candidate = coarse + step / 10.0;
        if (candidate < -90 || candidate > 90)
            continue;
        double score = projection_score(xs, ys, count, candidate, rows, size);
        if (score > best_score)
        {
            best_score = score;
            best_angle = candidate;
        }
    }
    free(xs);
    free(ys);
    free(rows);
    *angle = best_angle;
    return 0;
}

SDL_Surface *preprocess_prepare_word(const SDL_Surface *input)
{
    if (!input || input->w <= 0 || input->h <= 0
        || input->w > 100000 || input->h > 100000)
        return NULL;
    SDL_Surface *source = copy_rgba(input);
    SDL_Surface *output = SDL_CreateRGBSurfaceWithFormat(0,
        input->w * 2 + 8, input->h * 2 + 8, 32, SDL_PIXELFORMAT_RGBA32);
    if (!source || !output)
    {
        if (source)
            SDL_FreeSurface(source);
        if (output)
            SDL_FreeSurface(output);
        return NULL;
    }
    SDL_FillRect(output, NULL, SDL_MapRGB(output->format, 255, 255, 255));
    SDL_Rect position = { 4, 4, source->w * 2, source->h * 2 };
    SDL_SetSurfaceBlendMode(source, SDL_BLENDMODE_BLEND);
    int result = SDL_BlitScaled(source, NULL, output, &position);
    SDL_FreeSurface(source);
    if (result != 0)
    {
        SDL_FreeSurface(output);
        return NULL;
    }
    return output;
}
