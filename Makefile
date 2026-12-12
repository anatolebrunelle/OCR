
CC = gcc
CFLAGS = -Wall -Wextra -std=c99 -Iinclude \
         $(shell pkg-config --cflags sdl2 SDL2_image)
LDLIBS = $(shell pkg-config --libs sdl2 SDL2_image) -lm

HEADERS = $(wildcard include/*.h)

SOLVER_SRC = src/main.c src/grid.c src/solver.c
PREPROCESS_SRC = src/preprocessing_cli.c src/preprocessing.c
SPLIT_SRC = src/test.c src/split.c
GTK_CFLAGS = $(shell pkg-config --cflags gtk+-3.0)
GTK_LIBS   = $(shell pkg-config --libs gtk+-3.0)
OCR_OBJ = src/ocr.o src/preprocessing.o src/split.o src/grid.o src/solver.o \
          src/detect_char_lib.o src/cut_lib.o
APP_OBJ = src/app.o src/preprocessing.o src/split.o src/letter_prep.o \
          src/nn.o src/dataset.o src/grid.o src/solver.o \
          src/detect_char_lib.o src/cut_lib.o src/gridgen.o src/gridgen_ui.o src/demos_ui.o

TTF_CFLAGS = $(shell pkg-config --cflags SDL2_ttf)
TTF_LIBS   = $(shell pkg-config --libs SDL2_ttf)

all: ocr gridgen-demo solver preprocess-demo split-test detect-demo cut-demo app xor-demo \
     letter-demo dataset-gen dataset-import train predict

src/app.o src/gridgen_ui.o src/demos_ui.o: src/%.o: src/%.c $(HEADERS)
	$(CC) $(CFLAGS) $(GTK_CFLAGS) -c -o $@ $<

gridgen-demo: src/gridgen_demo.c src/gridgen.c src/grid.c $(HEADERS)
	$(CC) $(CFLAGS) -o $@ src/gridgen_demo.c src/gridgen.c src/grid.c

app: $(APP_OBJ)
	$(CC) $(CFLAGS) $(GTK_CFLAGS) -o $@ $(APP_OBJ) $(GTK_LIBS) $(LDLIBS)

ocr: $(OCR_OBJ)
	$(CC) $(CFLAGS) -o $@ $(OCR_OBJ) $(LDLIBS)
xor-demo: src/xor.c src/nn.c $(HEADERS)
	$(CC) $(CFLAGS) -o $@ src/xor.c src/nn.c -lm

letter-demo: src/letter_demo.c src/letter_prep.c $(HEADERS)
	$(CC) $(CFLAGS) -o $@ src/letter_demo.c src/letter_prep.c $(LDLIBS)

dataset-gen: src/dataset_gen.c src/dataset.c src/letter_prep.c src/augment.c \
	    $(HEADERS)
	$(CC) $(CFLAGS) $(TTF_CFLAGS) -o $@ src/dataset_gen.c src/dataset.c \
	    src/letter_prep.c src/augment.c $(LDLIBS) $(TTF_LIBS)

dataset-import: src/dataset_import.c src/dataset.c src/letter_prep.c \
	    src/augment.c src/preprocessing.c $(HEADERS)
	$(CC) $(CFLAGS) -o $@ src/dataset_import.c src/dataset.c \
	    src/letter_prep.c src/augment.c src/preprocessing.c $(LDLIBS)

train: src/train.c src/nn.c src/dataset.c $(HEADERS)
	$(CC) $(CFLAGS) -O2 -o $@ src/train.c src/nn.c src/dataset.c -lm

predict: src/predict.c src/nn.c src/dataset.c src/letter_prep.c $(HEADERS)
	$(CC) $(CFLAGS) -o $@ src/predict.c src/nn.c src/dataset.c \
	    src/letter_prep.c $(LDLIBS)
src/%.o: src/%.c $(HEADERS)
	$(CC) $(CFLAGS) -c -o $@ $<

src/detect_char_lib.o: src/detect_char.c $(HEADERS)
	$(CC) $(CFLAGS) -Dmain=detect_char_demo -Dscan=detect_scan \
	    -c -o $@ $<

src/cut_lib.o: src/cut.c $(HEADERS)
	$(CC) $(CFLAGS) -Dmain=cut_demo -Dscan=cut_scan -c -o $@ $<

solver: $(SOLVER_SRC)
	$(CC) $(CFLAGS) -o $@ $(SOLVER_SRC) $(LDLIBS)

preprocess-demo: $(PREPROCESS_SRC)
	$(CC) $(CFLAGS) -o $@ $(PREPROCESS_SRC) $(LDLIBS)

split-test: $(SPLIT_SRC)
	$(CC) $(CFLAGS) -o $@ $(SPLIT_SRC) $(LDLIBS)

detect-demo: src/detect_char.c
	$(CC) $(CFLAGS) -o $@ $< $(LDLIBS)

cut-demo: src/cut.c
	$(CC) $(CFLAGS) -o $@ $< $(LDLIBS)

clean:
	rm -f ocr gridgen-demo solver preprocess-demo split-test detect-demo cut-demo app xor-demo
	rm -f letter-demo dataset-gen dataset-import train predict
	rm -f src/*.o
	rm -rf out/

.PHONY: all clean
