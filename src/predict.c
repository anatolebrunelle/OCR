/*
** predict.c: checks a trained network.
**
** Usage:
**   predict WEIGHTS LETTER.png...            letter(s) recognised one by one
**   predict WEIGHTS --dir LETTER_DIR [--expect FILE]
**                                            every letter cut by ocr, shown
**                                            as text (and compared to FILE)
**   predict WEIGHTS --dataset DATASET        accuracy on a dataset
*/
#include "../include/dataset.h"
#include "../include/letter_prep.h"
#include "../include/nn.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PATH_BUF 1024
#define MAX_LINES 256
#define MAX_COLS 512
#define MAX_SHOWN 20 /* mismatches listed */
#define DOUBTFUL 0.6 /* below this confidence a letter is doubtful */

static void usage(const char *prog)
{
    fprintf(stderr, "Usage: %s WEIGHTS LETTER.png...\n", prog);
    fprintf(stderr, "       %s WEIGHTS --dir LETTER_DIR [--expect FILE]\n",
            prog);
    fprintf(stderr, "       %s WEIGHTS --dataset DATASET\n\n", prog);
    fprintf(stderr, "LETTER_DIR  the letter folder made by ocr ");
    fprintf(stderr, "(contains positions.txt)\n");
    fprintf(stderr, "FILE        text file with the expected letters, ");
    fprintf(stderr, "one line per grid line\n");
}

/* Most probable class of the last forward pass; its probability in conf. */
static int classify(Net *net, const double *input, double *conf)
{
    const double *out = nn_forward(net, input);
    int best = 0;

    for (int k = 1; k < net->n_out; k++)
        if (out[k] > out[best])
            best = k;
    *conf = out[best];
    return best;
}

static int cmd_images(Net *net, int count, char **files)
{
    double input[LETTER_PIXELS];
    int ret = 0;

    for (int i = 0; i < count; i++)
    {
        double conf;
        int best;

        if (letter_load(files[i], input) != 0)
        {
            fprintf(stderr, "%s: unusable letter image\n", files[i]);
            ret = 1;
            continue;
        }
        best = classify(net, input, &conf);
        printf("%s: %c (%.1f%%)\n", files[i], 'A' + best, 100.0 * conf);
    }
    return ret;
}

/* ---------- dataset ---------- */

static int cmd_dataset(Net *net, const char *path)
{
    Dataset *set = dataset_load(path);
    double input[LETTER_PIXELS];
    unsigned int good = 0;
    unsigned int seen[DATASET_CLASSES] = { 0 };
    unsigned int right[DATASET_CLASSES] = { 0 };
    unsigned int confused[DATASET_CLASSES][DATASET_CLASSES] = { { 0 } };

    if (set == NULL || set->size != LETTER_PIXELS)
    {
        fprintf(stderr, "Cannot read dataset %s\n", path);
        dataset_free(set);
        return 1;
    }
    for (unsigned int i = 0; i < set->count; i++)
    {
        double conf;
        int truth = set->labels[i];
        int best;

        dataset_get(set, i, input);
        best = classify(net, input, &conf);
        seen[truth]++;
        confused[truth][best]++;
        if (best == truth)
        {
            right[truth]++;
            good++;
        }
    }
    printf("accuracy: %u/%u = %.2f%%\n", good, set->count,
           100.0 * good / set->count);
    printf("most frequent confusions (expected -> recognised):\n");
    for (int shown = 0; shown < 8; shown++)
    {
        int bt = -1;
        int bp = -1;

        for (int t = 0; t < DATASET_CLASSES; t++)
            for (int p = 0; p < DATASET_CLASSES; p++)
                if (t != p && confused[t][p] > 0
                    && (bt < 0 || confused[t][p] > confused[bt][bp]))
                {
                    bt = t;
                    bp = p;
                }
        if (bt < 0)
            break;
        printf("  %c -> %c : %u times\n", 'A' + bt, 'A' + bp, confused[bt][bp]);
        confused[bt][bp] = 0;
    }
    dataset_free(set);
    return 0;
}

/* ---------- letters cut by ocr ---------- */

/* Reads the expected letters, one text line per line. Returns the count. */
static int read_expected(const char *path, char expected[][MAX_COLS])
{
    FILE *file = fopen(path, "r");
    int count = 0;

    if (file == NULL)
        return -1;
    while (count < MAX_LINES && fgets(expected[count], MAX_COLS, file))
    {
        expected[count][strcspn(expected[count], "\r\n")] = '\0';
        count++;
    }
    fclose(file);
    return count;
}

struct stats
{
    int total;
    int compared;
    int wrong;
    int doubtful;
};

static void compare(const char expected[][MAX_COLS], int lines, int line,
                    int col, char got, double conf, struct stats *st)
{
    char want;

    if (line >= lines || col >= MAX_COLS || expected[line][col] == '\0')
        return;
    want = expected[line][col];
    st->compared++;
    if (want == got)
        return;
    if (st->wrong < MAX_SHOWN)
        printf("  line %d, column %d: expected %c, got %c (%.1f%%)\n",
               line + 1, col + 1, want, got, 100.0 * conf);
    st->wrong++;
}

static int cmd_dir(Net *net, const char *dir, const char *expect_path)
{
    static char expected[MAX_LINES][MAX_COLS];
    char path[PATH_BUF];
    double input[LETTER_PIXELS];
    struct stats st = { 0, 0, 0, 0 };
    int lines = 0;
    int line;
    int number;
    int current = -1;
    int col = 0;
    FILE *file;

    if (expect_path != NULL && (lines = read_expected(expect_path, expected))
        < 0)
    {
        fprintf(stderr, "Cannot read %s\n", expect_path);
        return 1;
    }
    snprintf(path, sizeof(path), "%s/positions.txt", dir);
    file = fopen(path, "r");
    if (file == NULL)
    {
        fprintf(stderr, "Cannot read %s (run ocr first)\n", path);
        return 1;
    }
    while (fscanf(file, "%d %d %*d %*d %*d %*d", &number, &line) == 2)
    {
        double conf = 0.0;
        char letter = '?';

        if (line != current)
        {
            if (current >= 0)
                putchar('\n');
            current = line;
            col = 0;
        }
        snprintf(path, sizeof(path), "%s/letters%d.png", dir, number);
        if (letter_load(path, input) == 0)
            letter = (char)('A' + classify(net, input, &conf));
        putchar(letter);
        st.total++;
        if (conf < DOUBTFUL)
            st.doubtful++;
        compare((const char (*)[MAX_COLS])expected, lines, line, col, letter,
                conf, &st);
        col++;
    }
    fclose(file);
    printf("\n%d letters, %d doubtful (confidence < %.0f%%)\n", st.total,
           st.doubtful, 100.0 * DOUBTFUL);
    if (expect_path != NULL)
        printf("compared with %s: %d/%d correct = %.2f%%\n", expect_path,
               st.compared - st.wrong, st.compared,
               st.compared ? 100.0 * (st.compared - st.wrong) / st.compared
                           : 0.0);
    return 0;
}

int main(int argc, char **argv)
{
    Net *net;
    int ret;

    if (argc < 3)
    {
        usage(argv[0]);
        return 1;
    }
    net = nn_load(argv[1]);
    if (net == NULL || net->n_in != LETTER_PIXELS)
    {
        fprintf(stderr, "Cannot read weights %s\n", argv[1]);
        nn_free(net);
        return 1;
    }
    if (strcmp(argv[2], "--dataset") == 0 && argc == 4)
        ret = cmd_dataset(net, argv[3]);
    else if (strcmp(argv[2], "--dir") == 0 && argc == 4)
        ret = cmd_dir(net, argv[3], NULL);
    else if (strcmp(argv[2], "--dir") == 0 && argc == 6
             && strcmp(argv[4], "--expect") == 0)
        ret = cmd_dir(net, argv[3], argv[5]);
    else if (argv[2][0] != '-')
        ret = cmd_images(net, argc - 2, argv + 2);
    else
    {
        usage(argv[0]);
        ret = 1;
    }
    nn_free(net);
    return ret;
}
