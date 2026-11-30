#include <stdio.h>

#include "../include/letter_prep.h"

/* test:
make clean && make ocr letter-demo
./ocr img/level_1_image_1.png out
./letter-demo out/grid/letter/letters{1,2,3}.png
*/

/* Prints the normalised version of each letter image given as argument. */
int main(int argc, char **argv)
{
    double input[LETTER_PIXELS];
    int ret = 0;

    for (int i = 1; i < argc; i++)
    {
        if (letter_load(argv[i], input) != 0)
        {
            fprintf(stderr, "%s: unusable letter image\n", argv[i]);
            ret = 1;
            continue;
        }
        printf("%s\n", argv[i]);
        letter_print(input);
    }
    return ret;
}
