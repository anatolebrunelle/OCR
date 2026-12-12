# OCR
OCR for word searches in C

## Main program (ocr)

Dependencies: SDL2, SDL2_image and pkg-config. Build: `make`.

```sh
./ocr img/level_1_image_1.png out
./ocr img/level_2_image_1.png out --auto
./ocr solve tests/grid.txt horizontal
```

`./ocr IMAGE OUTDIR [--auto | --rotate DEGREES]` corrects the rotation
before detecting the grid and the word list. Automatic rotation is the
default. Use `--rotate DEGREES` to choose the angle manually instead.
A positive angle is counterclockwise. Each piece is cleaned before its
letters are extracted.
Each step is saved in `OUTDIR`:

- `01_rotated.png`, `02_gray.png`, `03_bw.png`, `04_clean.png`
- `split/` : `grid.png` and one `word<n>.png` per word of the list
- `grid/letter/` and `words/word<n>/letter/`: one image per letter,
  `letters<n>.png`, numbered in reading order (lines from top to bottom,
  then left to right), and `positions.txt` with one line
  `n line x1 y1 x2 y2` per letter (text line number, box in the piece)

After cutting, `./ocr` prints the shape of the grid, for example
`grid : 17 lines of 17 letters`, and warns with `IRREGULAR` when the lines
do not all have the same length (a letter is missing or extra).

`./ocr solve GRID_FILE WORD` solves a word in a text grid, like the
`solver` program (`(x0,y0)(x1,y1)` or `Not found`).

Each part can still be run on its own: `solver`, `preprocess-demo`,
`split-test`, `detect-demo` and `cut-demo`. `make clean` removes everything.

## Training set from images

`dataset-gen` draws the letters from fonts. The second way, `dataset-import`,
reads a folder of letter images with one sub-folder per letter (`CA`, `CB`,
... `CZ`, or `A`, `B`, ... `Z`), such as the 94-Class-ASCII-Image-OCR-Data
repository. Other folders (lowercase, digits, symbols) are ignored.

    make dataset-import
    ./dataset-import dataset.bin PATH/TO/REPOSITORY
    ./train dataset.bin weights.bin

Each image is turned black and white and normalised like a letter cut out of
a real grid, then added to the set. Options: `-n 3` adds deformed copies of
every image, `-m 200` keeps at most 200 images per letter (chosen with the
seed `-s`), `-a other.bin` starts from an existing set (for example a
`dataset-gen` one) so the two methods can be mixed, `-g` keeps the gray
levels instead of turning the image black and white. A warning is printed if
a letter has no image.

## Demos in the application

The **Demos** button of the toolbar slides a hidden panel with one button per
program (grayscale, black and white, rotation, split, detect, cut, full OCR,
letter prep, predict, XOR, dataset, dataset from images, train, solver), so that nothing has to be
typed during a demonstration. Run `make` first: the buttons start the
programs built in the project folder and show their output in a log window;
the demos that produce an image show it in the "After" pane (they use the
opened image and the rotation slider). `Dataset` writes `dataset_demo.bin`
and `Train (log)` trains on it (15 epochs) into `weights_demo.bin`, so the
provided `weights.bin` is never overwritten.

## Grid creator

In the application (`make app`, `./app`), the **Create Grid** button opens a
window that builds a word search with a live preview: grid size, words (one
per line), diagonal / backwards words, **Shuffle letters** and **Show
solution**. The words that do not fit are left out and reported.
**Save image** writes a PNG in the same style as `img/` (word list on the
left, grid on the right), **Save text** writes one grid line per line (usable
with `./solver` and `./ocr solve`), and **Use in app** opens the grid
directly for the OCR.

Without the window: `make gridgen-demo` then
`./gridgen-demo 12 10 -d -b -s 7 RELAX CALM EASY` (`-d` diagonals,
`-b` backwards, `-s` seed). Code: `src/gridgen.c` (generation) and
`src/gridgen_ui.c` (window).

## Preprocessing

Dependencies: SDL2, SDL2_image and pkg-config.

```sh
make preprocess-demo
./preprocess-demo img/level_1_image_1.png gray.png --gray
./preprocess-demo img/level_2_image_1.png bw.png --bw
./preprocess-demo img/level_2_image_1.png rotated.png --auto
./preprocess-demo img/level_2_image_1.png cleaned.png --auto --clean
./preprocess-demo img/level_2_image_1.png contrast.png --contrast
./preprocess-demo img/level_2_image_1.png denoised.png --denoise
./preprocess-demo img/level_2_image_1.png manual.png --rotate 25 --clean
```

The options `--gray`, `--bw`, `--contrast`, `--denoise`, `--clean`,
`--auto` and `--rotate DEGREES` run in the order given.
`--clean` removes isolated noise, stretches the grayscale contrast,
binarizes the image and cleans small connected components. Long broken
lines are repaired without thickening the letters.
The result is saved in PNG format.

The automatic correction searches from -90 to 90 degrees. It aligns text
lines but does not recognize whether a page is upside down. Manual rotation
remains available for that case.

In the graphical application, click `Auto rotation` to set the angle,
or adjust the slider manually. `Solve Grid` cleans the grid and each word
before letter extraction. Word images are enlarged and given a white
margin so that the existing character frames do not overlap or get clipped.
The grid and word list are located on the rotated colour image to preserve
the existing detector's handling of pale coloured words.

The functions are declared in `include/preprocessing.h`.
Image functions return a new `SDL_Surface *` to be freed with
`SDL_FreeSurface`. The input image is not modified.
`preprocess_find_angle` writes the correction angle and returns 0 on
success, or -1 on failure.

Build: `make solver`, `make preprocess-demo` or `make split-test`.

## Letter recognition (neural network)

Dependencies: SDL2, SDL2_image, **SDL2_ttf** and pkg-config. Build: `make`
(or `make letter-demo dataset-gen train predict xor-demo`).

A letter image (any size) is normalised to 28x28 pixels (784 values in
[0, 1], ink = 1), then given to a network with one hidden layer:
784 inputs, 128 sigmoid neurons, 26 softmax outputs (A to Z), about 104,000
weights. It is trained by gradient descent (backpropagation, cross-entropy
loss) on letters drawn from TrueType fonts and slightly deformed.

| Program | Role |
| --- | --- |
| `xor-demo` | first prototype: the network learns XNOR |
| `letter-demo` | shows the normalised version of letter images |
| `dataset-gen` | builds the training set from fonts |
| `train` | trains the network and writes the weights |
| `predict` | checks a trained network |

Files: `weights.bin` (trained weights, used by the application),
`dataset.bin` (a small training set), `tests/level1_grid.txt` (the expected
letters of `img/level_1_image_1.png`, one line per grid line).

### Quick check with the provided weights

```sh
make ocr predict
./ocr img/level_1_image_1.png out
./predict weights.bin out/grid/letter/letters1.png
./predict weights.bin --dir out/grid/letter --expect tests/level1_grid.txt
```

The first `predict` prints `out/grid/letter/letters1.png: P (99.9%)`.
The second prints the recognised grid and compares it with the expected one:
`compared with tests/level1_grid.txt: 289/289 correct = 100.00%`.
Letters with a confidence below 60% are counted as doubtful.

### Normalisation of a letter

```sh
make letter-demo
./letter-demo out/grid/letter/letters1.png out/words/word1/letter/letters1.png
```

Prints each letter as 28 lines of text (`@` is full ink, a space is
background, the characters in between are shades of gray: they come from
the averaging done when the letter is resized).

### Train from scratch

```sh
make dataset-gen train predict
./dataset-gen dataset.bin -n 4 -f 25 /usr/share/fonts
./train dataset.bin weights.bin
```

`dataset-gen OUTPUT [-n VARIANTS] [-f MAX_FONTS] [-s SEED] FONT_OR_DIR...`
draws the 26 letters with each font (symbol and italic fonts are skipped).
The first variant of a font is plain, the next ones are deformed (rotation,
scale, shift, stroke thickness, noise). `-f` limits the number of fonts,
chosen with the seed: the same seed gives the same fonts on any machine.
It prints `N fonts used (M found), S samples written to ...`.

`train DATASET WEIGHTS [-e EPOCHS] [-n HIDDEN] [-r RATE] [-s SEED]`
(defaults: 15 epochs, 128 hidden neurons, rate 0.05, seed 1) keeps 10% of
the samples aside and prints one line per epoch:

```
epoch  15/15  loss 0.0103  validation 93.5%
```

The loss should go down and the validation up. With 25 fonts it takes about
15 seconds. Use another output name (for example `demo_weights.bin`) to
keep the provided `weights.bin`.

### Test on fonts never seen

```sh
./dataset-gen test.bin -n 2 -f 25 -s 2 /usr/share/fonts
./predict weights.bin --dataset test.bin
```

Another seed selects other fonts, so this is a fair measure. It prints the
accuracy and the most frequent confusions (`Q -> O`, `J -> I`, ...).
Expect about 93% with the small training set and more with more fonts
(`./dataset-gen big.bin -n 6 /usr/share/fonts`: about 98.6% on the
validation set; do not commit `big.bin`).

### Other uses of `predict`

```sh
./predict weights.bin LETTER.png...            # one letter at a time
./predict weights.bin --dir LETTER_DIR         # grid as text, no comparison
./predict weights.bin --dir LETTER_DIR --expect FILE
./predict weights.bin --dataset DATASET
```

`LETTER_DIR` is a `letter` folder made by `./ocr` (it contains
`positions.txt`). `FILE` contains the expected letters, one grid line per
line.

### Prototype

```sh
make xor-demo
./xor-demo
```

Prints the four outputs of XNOR (about 1, 0, 0, 1).

### Code

The network is in `include/nn.h` and `src/nn.c` (create, forward pass,
one training step, save, load), the training sets in `include/dataset.h`
and `src/dataset.c`, the normalisation in `include/letter_prep.h` and
`src/letter_prep.c`. The same normalisation is used for the training set
and for the real letters.

Preprocessing checks on the current repository: level 1 still produces
289 letters and 288/289 correct predictions, matching the previous version.
Level 2 is corrected by 25 degrees and produces 56 grid letters and ten
words with the expected letter counts. The GTK application still needs
to be checked in an environment with GTK installed.
