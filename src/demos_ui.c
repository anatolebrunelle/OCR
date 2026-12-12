/* Demo buttons: each one runs the matching program(s) of the Makefile and
** shows what they print in a log window. The panel is hidden by default. */

#include "../include/demos_ui.h"

#include <stdarg.h>
#include <string.h>

#define FONT_DIR "/usr/share/fonts"
#define DEMO_EPOCHS "15"

typedef enum {
    DEMO_GRAY, DEMO_BW, DEMO_ROTATE, DEMO_SPLIT, DEMO_DETECT, DEMO_CUT,
    DEMO_OCR, DEMO_LETTER, DEMO_PREDICT, DEMO_XOR, DEMO_DATASET,
    DEMO_DATASET_IMG, DEMO_TRAIN, DEMO_SOLVER
} DemoId;

typedef struct {
    const char *label;
    const char *tip;
    DemoId id;
} DemoInfo;

static const DemoInfo DEMOS[] = {
    { "Grayscale", "preprocess-demo --gray on the opened image", DEMO_GRAY },
    { "Black & white", "preprocess-demo --bw", DEMO_BW },
    { "Rotation", "preprocess-demo --rotate with the slider angle",
        DEMO_ROTATE },
    { "Split", "split-test: finds the grid and the word list", DEMO_SPLIT },
    { "Detect letters", "detect-demo on the grid", DEMO_DETECT },
    { "Cut letters", "cut-demo: one image per letter", DEMO_CUT },
    { "Full OCR", "./ocr: the whole chain, step by step", DEMO_OCR },
    { "Letter prep", "letter-demo: letters normalised to 28x28", DEMO_LETTER },
    { "Predict", "predict: the network reads the grid", DEMO_PREDICT },
    { "XOR", "xor-demo: first neural network prototype", DEMO_XOR },
    { "Dataset", "dataset-gen: training set built from fonts", DEMO_DATASET },
    { "Dataset (images)", "dataset-import: training set built from a folder "
        "of letter images (CA, CB, ... CZ)", DEMO_DATASET_IMG },
    { "Train (log)", "train: " DEMO_EPOCHS " epochs, weights_demo.bin",
        DEMO_TRAIN },
    { "Solver", "solver: finds a word in a text grid", DEMO_SOLVER },
};

typedef struct {
    char **argv;
    char *cwd;
} Step;

typedef struct {
    GtkWindow *parent;
    DemoHost host;
    GtkWidget *panel;       /* the buttons, disabled while a demo runs */
    GtkWidget *log_window;
    GtkWidget *log_view;
    char *home;             /* project folder (where the binaries are) */
    char *work;             /* scratch folder of the demos */

    GPtrArray *steps;       /* of Step *, of the demo being run */
    guint next_step;
    char *result;           /* image to show when the demo is over */
    GSubprocess *proc;
    GDataInputStream *input;
} DemosUI;

/* ---------- log window ---------- */

static void log_append(DemosUI *ui, const char *text)
{
    GtkTextBuffer *buf = gtk_text_view_get_buffer(GTK_TEXT_VIEW(ui->log_view));
    GtkTextIter end;
    char *valid = g_utf8_make_valid(text, -1);
    GtkTextMark *mark;

    gtk_text_buffer_get_end_iter(buf, &end);
    gtk_text_buffer_insert(buf, &end, valid, -1);
    g_free(valid);
    gtk_text_buffer_get_end_iter(buf, &end);
    mark = gtk_text_buffer_create_mark(buf, NULL, &end, FALSE);
    gtk_text_view_scroll_mark_onscreen(GTK_TEXT_VIEW(ui->log_view), mark);
    gtk_text_buffer_delete_mark(buf, mark);
}

static void log_open(DemosUI *ui, const char *title)
{
    GtkWidget *scroll;

    if (!ui->log_window)
    {
        ui->log_window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
        gtk_window_set_default_size(GTK_WINDOW(ui->log_window), 760, 420);
        gtk_window_set_transient_for(GTK_WINDOW(ui->log_window), ui->parent);
        ui->log_view = gtk_text_view_new();
        gtk_text_view_set_monospace(GTK_TEXT_VIEW(ui->log_view), TRUE);
        gtk_text_view_set_editable(GTK_TEXT_VIEW(ui->log_view), FALSE);
        scroll = gtk_scrolled_window_new(NULL, NULL);
        gtk_container_add(GTK_CONTAINER(scroll), ui->log_view);
        gtk_container_add(GTK_CONTAINER(ui->log_window), scroll);
        /* closing only hides it, the text view is reused */
        g_signal_connect(ui->log_window, "delete-event",
            G_CALLBACK(gtk_widget_hide_on_delete), NULL);
    }
    gtk_text_buffer_set_text(
        gtk_text_view_get_buffer(GTK_TEXT_VIEW(ui->log_view)), "", -1);
    gtk_window_set_title(GTK_WINDOW(ui->log_window), title);
    gtk_widget_show_all(ui->log_window);
}

static void message(DemosUI *ui, const char *text)
{
    GtkWidget *d = gtk_message_dialog_new(ui->parent, GTK_DIALOG_MODAL,
        GTK_MESSAGE_ERROR, GTK_BUTTONS_CLOSE, "%s", text);

    gtk_dialog_run(GTK_DIALOG(d));
    gtk_widget_destroy(d);
}

/* ---------- running the steps, one after the other ---------- */

static void step_free(gpointer p)
{
    Step *s = p;

    g_strfreev(s->argv);
    g_free(s->cwd);
    g_free(s);
}

/* Adds a step: cwd (or NULL), then the program and its arguments, NULL
** terminated. A program starting with "./" is looked for in the project
** folder. */
static void add_step(DemosUI *ui, const char *cwd, ...)
{
    GPtrArray *args = g_ptr_array_new();
    Step *s = g_new0(Step, 1);
    va_list ap;
    const char *a;

    va_start(ap, cwd);
    while ((a = va_arg(ap, const char *)) != NULL)
    {
        if (args->len == 0 && strncmp(a, "./", 2) == 0)
            g_ptr_array_add(args, g_build_filename(ui->home, a + 2, NULL));
        else
            g_ptr_array_add(args, g_strdup(a));
    }
    va_end(ap);
    g_ptr_array_add(args, NULL);
    s->argv = (char **)g_ptr_array_free(args, FALSE);
    s->cwd = g_strdup(cwd);
    g_ptr_array_add(ui->steps, s);
}

static void finish(DemosUI *ui, int ok)
{
    gtk_widget_set_sensitive(ui->panel, TRUE);
    if (ok && ui->result && g_file_test(ui->result, G_FILE_TEST_EXISTS))
        ui->host.show_result(ui->result, ui->host.data);
    g_clear_object(&ui->input);
    g_clear_object(&ui->proc);
    log_append(ui, ok ? "\n[done]\n" : "\n[stopped]\n");
}

static void start_step(DemosUI *ui);

static void on_waited(GObject *src, GAsyncResult *res, gpointer data)
{
    DemosUI *ui = data;
    GSubprocess *proc = G_SUBPROCESS(src);
    int code;

    g_subprocess_wait_finish(proc, res, NULL);
    code = g_subprocess_get_if_exited(proc)
        ? g_subprocess_get_exit_status(proc) : -1;
    g_clear_object(&ui->input);
    g_clear_object(&ui->proc);
    if (code != 0)
    {
        char msg[64];

        g_snprintf(msg, sizeof(msg), "[exit status %d]\n", code);
        log_append(ui, msg);
        finish(ui, 0);
        return;
    }
    ui->next_step++;
    if (ui->next_step < ui->steps->len)
        start_step(ui);
    else
        finish(ui, 1);
}

static void read_line(DemosUI *ui);

static void on_line(GObject *src, GAsyncResult *res, gpointer data)
{
    DemosUI *ui = data;
    char *line = g_data_input_stream_read_line_finish(
        G_DATA_INPUT_STREAM(src), res, NULL, NULL);

    if (line)
    {
        log_append(ui, line);
        log_append(ui, "\n");
        g_free(line);
        read_line(ui);
    }
    else
        g_subprocess_wait_async(ui->proc, NULL, on_waited, ui);
}

static void read_line(DemosUI *ui)
{
    g_data_input_stream_read_line_async(ui->input, G_PRIORITY_DEFAULT, NULL,
        on_line, ui);
}

static void start_step(DemosUI *ui)
{
    Step *s = g_ptr_array_index(ui->steps, ui->next_step);
    GSubprocessLauncher *l = g_subprocess_launcher_new(
        G_SUBPROCESS_FLAGS_STDOUT_PIPE | G_SUBPROCESS_FLAGS_STDERR_MERGE);
    GError *err = NULL;
    char *cmd = g_strjoinv(" ", s->argv);
    char *shown = g_strdup_printf("$ %s\n", cmd);
    char **argv = s->argv;
    char *line_buffered[64];

    log_append(ui, shown);
    g_free(shown);
    g_free(cmd);
    if (s->cwd)
        g_subprocess_launcher_set_cwd(l, s->cwd);

    /* stdout of a pipe is block buffered: ask for lines, so that the log
    ** (for example the epochs of the training) fills in live */
    if (g_find_program_in_path("stdbuf") && g_strv_length(argv) < 60)
    {
        int n = 0;

        line_buffered[n++] = "stdbuf";
        line_buffered[n++] = "-oL";
        for (int i = 0; argv[i]; i++)
            line_buffered[n++] = argv[i];
        line_buffered[n] = NULL;
        ui->proc = g_subprocess_launcher_spawnv(l,
            (const char *const *)line_buffered, &err);
    }
    else
        ui->proc = g_subprocess_launcher_spawnv(l,
            (const char *const *)argv, &err);
    g_object_unref(l);

    if (!ui->proc)
    {
        log_append(ui, err ? err->message : "Cannot start the program\n");
        g_clear_error(&err);
        finish(ui, 0);
        return;
    }
    ui->input = g_data_input_stream_new(
        g_subprocess_get_stdout_pipe(ui->proc));
    read_line(ui);
}

/* Runs the steps prepared in ui->steps. */
static void run_steps(DemosUI *ui, const char *title)
{
    for (guint i = 0; i < ui->steps->len; i++)
    {
        Step *s = g_ptr_array_index(ui->steps, i);

        if (!g_file_test(s->argv[0], G_FILE_TEST_IS_EXECUTABLE)
            && !g_find_program_in_path(s->argv[0]))
        {
            char *msg = g_strdup_printf("%s not found.\nRun `make` in the "
                "project folder first.", s->argv[0]);

            message(ui, msg);
            g_free(msg);
            return;
        }
    }
    log_open(ui, title);
    gtk_widget_set_sensitive(ui->panel, FALSE);
    ui->next_step = 0;
    start_step(ui);
}

/* ---------- the demos ---------- */

static void reset_work(DemosUI *ui, const char *sub)
{
    char *dir = g_build_filename(ui->work, sub, NULL);

    g_mkdir_with_parents(dir, 0755);
    g_free(dir);
}

/* Asks the word to look for and the text grid to look in. */
static int ask_solver(DemosUI *ui, char **grid, char **word)
{
    GtkWidget *d = gtk_dialog_new_with_buttons("Solver", ui->parent,
        GTK_DIALOG_MODAL, "_Cancel", GTK_RESPONSE_CANCEL, "_Solve",
        GTK_RESPONSE_ACCEPT, NULL);
    GtkWidget *box = gtk_dialog_get_content_area(GTK_DIALOG(d));
    GtkWidget *entry = gtk_entry_new();
    GtkWidget *chooser = gtk_file_chooser_button_new("Text grid",
        GTK_FILE_CHOOSER_ACTION_OPEN);
    char *def = g_build_filename(ui->home, "tests", "grid.txt", NULL);
    int ok = 0;

    gtk_file_chooser_set_filename(GTK_FILE_CHOOSER(chooser), def);
    g_free(def);
    gtk_entry_set_text(GTK_ENTRY(entry), "HORIZONTAL");
    gtk_entry_set_activates_default(GTK_ENTRY(entry), TRUE);
    gtk_dialog_set_default_response(GTK_DIALOG(d), GTK_RESPONSE_ACCEPT);
    gtk_container_set_border_width(GTK_CONTAINER(box), 10);
    gtk_box_set_spacing(GTK_BOX(box), 6);
    gtk_box_pack_start(GTK_BOX(box), gtk_label_new("Word to find"),
        FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(box), entry, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(box), gtk_label_new("Text grid"),
        FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(box), chooser, FALSE, FALSE, 0);
    gtk_widget_show_all(box);

    if (gtk_dialog_run(GTK_DIALOG(d)) == GTK_RESPONSE_ACCEPT)
    {
        *word = g_strdup(gtk_entry_get_text(GTK_ENTRY(entry)));
        *grid = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(chooser));
        ok = *grid && **word;
    }
    gtk_widget_destroy(d);
    return ok;
}

/* Asks the folder of letter images (CA, CB, ... CZ). NULL if cancelled. */
static char *ask_image_folder(DemosUI *ui)
{
    GtkWidget *d = gtk_file_chooser_dialog_new("Folder of letter images",
        ui->parent, GTK_FILE_CHOOSER_ACTION_SELECT_FOLDER, "_Cancel",
        GTK_RESPONSE_CANCEL, "_Open", GTK_RESPONSE_ACCEPT, NULL);
    char *path = NULL;

    if (gtk_dialog_run(GTK_DIALOG(d)) == GTK_RESPONSE_ACCEPT)
        path = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(d));
    gtk_widget_destroy(d);
    return path;
}

/* The preprocessing of the opened image, as the other demos need it. */
static void add_preprocess(DemosUI *ui, const char *img, const char *out,
    const char *mode, double angle)
{
    char ang[32];

    g_snprintf(ang, sizeof(ang), "%g", angle);
    if (angle != 0.0 && strcmp(mode, "--rotate") != 0)
        add_step(ui, NULL, "./preprocess-demo", img, out, "--rotate", ang,
            mode, NULL);
    else if (strcmp(mode, "--rotate") == 0)
        add_step(ui, NULL, "./preprocess-demo", img, out, mode, ang, NULL);
    else
        add_step(ui, NULL, "./preprocess-demo", img, out, mode, NULL);
}

/* Split of the black and white image, in work/split. */
static void add_split(DemosUI *ui, const char *img, double angle)
{
    char *bw = g_build_filename(ui->work, "bw.png", NULL);
    char *split = g_build_filename(ui->work, "split", NULL);

    reset_work(ui, "split");
    add_preprocess(ui, img, bw, "--bw", angle);
    add_step(ui, NULL, "./split-test", bw, split, NULL);
    g_free(bw);
    g_free(split);
}

/* ./ocr on the opened image, in work/out. */
static void add_ocr(DemosUI *ui, const char *img, double angle)
{
    char *out = g_build_filename(ui->work, "out", NULL);
    char ang[32];

    g_snprintf(ang, sizeof(ang), "%g", angle);
    if (angle != 0.0)
        add_step(ui, NULL, "./ocr", img, out, "--rotate", ang, NULL);
    else
        add_step(ui, NULL, "./ocr", img, out, NULL);
    g_free(out);
}

static void on_demo(GtkWidget *button, gpointer data)
{
    DemosUI *ui = data;
    DemoId id = (DemoId)GPOINTER_TO_INT(
        g_object_get_data(G_OBJECT(button), "demo"));
    const char *img = ui->host.image_path(ui->host.data);
    double angle = ui->host.angle(ui->host.data);
    char *p1 = NULL, *p2 = NULL, *p3 = NULL;
    char *grid = NULL, *word = NULL;
    const char *title = gtk_button_get_label(GTK_BUTTON(button));
    char *w = ui->work;
    gboolean needs_image = id != DEMO_XOR && id != DEMO_DATASET
        && id != DEMO_DATASET_IMG && id != DEMO_TRAIN && id != DEMO_SOLVER;

    if (needs_image && !img)
    {
        message(ui, "Open an image first.");
        return;
    }
    g_mkdir_with_parents(w, 0755);
    g_ptr_array_set_size(ui->steps, 0);
    g_clear_pointer(&ui->result, g_free);

    switch (id)
    {
    case DEMO_GRAY:
    case DEMO_BW:
    case DEMO_ROTATE:
        ui->result = g_build_filename(w, "preprocessed.png", NULL);
        add_preprocess(ui, img, ui->result,
            id == DEMO_GRAY ? "--gray" : id == DEMO_BW ? "--bw" : "--rotate",
            angle);
        break;
    case DEMO_SPLIT:
        add_split(ui, img, angle);
        ui->result = g_build_filename(w, "split", "grid.png", NULL);
        break;
    case DEMO_DETECT:
    case DEMO_CUT:
        p1 = g_build_filename(w, "split", NULL);
        add_split(ui, img, angle);
        add_step(ui, p1, "./detect-demo", "grid.png", NULL);
        if (id == DEMO_CUT)
            add_step(ui, p1, "./cut-demo", NULL);
        ui->result = g_build_filename(p1,
            id == DEMO_CUT ? "letter/letters1.png" : "to_cut.png", NULL);
        break;
    case DEMO_OCR:
        add_ocr(ui, img, angle);
        ui->result = g_build_filename(w, "out", "split", "grid.png", NULL);
        break;
    case DEMO_LETTER:
    case DEMO_PREDICT:
        add_ocr(ui, img, angle);
        p1 = g_build_filename(w, "out", "grid", "letter", NULL);
        p2 = g_build_filename(p1, "letters1.png", NULL);
        p3 = g_build_filename(p1, "letters2.png", NULL);
        if (id == DEMO_LETTER)
            add_step(ui, NULL, "./letter-demo", p2, p3, NULL);
        else
            add_step(ui, NULL, "./predict", "weights.bin", "--dir", p1, NULL);
        ui->result = g_build_filename(w, "out", "split", "grid.png", NULL);
        break;
    case DEMO_XOR:
        add_step(ui, NULL, "./xor-demo", NULL);
        break;
    case DEMO_DATASET:
        add_step(ui, NULL, "./dataset-gen", "dataset_demo.bin", "-n", "2",
            "-f", "25", FONT_DIR, NULL);
        break;
    case DEMO_DATASET_IMG:
        grid = ask_image_folder(ui);
        if (grid == NULL)
            return;
        /* -m: a quick demo, not the whole repository */
        add_step(ui, NULL, "./dataset-import", "dataset_demo.bin", "-m",
            "40", grid, NULL);
        g_free(grid);
        grid = NULL;
        break;
    case DEMO_TRAIN:
        if (!g_file_test("dataset_demo.bin", G_FILE_TEST_EXISTS))
            add_step(ui, NULL, "./dataset-gen", "dataset_demo.bin", "-n",
                "2", "-f", "25", FONT_DIR, NULL);
        add_step(ui, NULL, "./train", "dataset_demo.bin",
            "weights_demo.bin", "-e", DEMO_EPOCHS, NULL);
        break;
    case DEMO_SOLVER:
        if (ask_solver(ui, &grid, &word))
            add_step(ui, NULL, "./solver", grid, word, NULL);
        g_free(grid);
        g_free(word);
        if (ui->steps->len == 0)
            return;
        break;
    }
    g_free(p1);
    g_free(p2);
    g_free(p3);
    run_steps(ui, title);
}

/* ---------- panel ---------- */

static void on_toggle(GtkToggleButton *t, gpointer revealer)
{
    gboolean on = gtk_toggle_button_get_active(t);

    gtk_revealer_set_reveal_child(GTK_REVEALER(revealer), on);
    gtk_button_set_label(GTK_BUTTON(t), on ? "Demos \xe2\x96\xb4"
                                           : "Demos \xe2\x96\xbe");
}

GtkWidget *demos_ui_new(GtkWindow *parent, const DemoHost *host,
    GtkWidget **toggle_out)
{
    DemosUI *ui = g_new0(DemosUI, 1);
    GtkWidget *revealer = gtk_revealer_new();
    GtkWidget *flow = gtk_flow_box_new();

    ui->parent = parent;
    ui->host = *host;
    ui->home = g_get_current_dir();
    ui->work = g_build_filename(g_get_tmp_dir(), "ocr_demo", NULL);
    ui->steps = g_ptr_array_new_with_free_func(step_free);

    gtk_flow_box_set_selection_mode(GTK_FLOW_BOX(flow), GTK_SELECTION_NONE);
    gtk_flow_box_set_homogeneous(GTK_FLOW_BOX(flow), FALSE);
    gtk_flow_box_set_max_children_per_line(GTK_FLOW_BOX(flow), 20);
    gtk_flow_box_set_column_spacing(GTK_FLOW_BOX(flow), 4);
    gtk_flow_box_set_row_spacing(GTK_FLOW_BOX(flow), 4);
    for (guint i = 0; i < G_N_ELEMENTS(DEMOS); i++)
    {
        GtkWidget *b = gtk_button_new_with_label(DEMOS[i].label);

        gtk_widget_set_tooltip_text(b, DEMOS[i].tip);
        g_object_set_data(G_OBJECT(b), "demo",
            GINT_TO_POINTER((int)DEMOS[i].id));
        g_signal_connect(b, "clicked", G_CALLBACK(on_demo), ui);
        gtk_container_add(GTK_CONTAINER(flow), b);
    }
    ui->panel = flow;
    gtk_widget_set_margin_start(flow, 5);
    gtk_widget_set_margin_end(flow, 5);
    gtk_revealer_set_transition_type(GTK_REVEALER(revealer),
        GTK_REVEALER_TRANSITION_TYPE_SLIDE_DOWN);
    gtk_revealer_set_transition_duration(GTK_REVEALER(revealer), 250);
    gtk_container_add(GTK_CONTAINER(revealer), flow);

    *toggle_out = gtk_toggle_button_new_with_label("Demos \xe2\x96\xbe");
    g_signal_connect(*toggle_out, "toggled", G_CALLBACK(on_toggle), revealer);
    return revealer;
}
