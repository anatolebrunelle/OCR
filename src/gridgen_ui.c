/* Grid creator window: the grid is rebuilt and redrawn as soon as the size,
** the options or the words change. */

#include "../include/gridgen_ui.h"
#include "../include/gridgen.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CELL 36.0       /* cell size in the exported image, in px */
#define MARGIN 24.0
#define LIST_GAP 32.0
#define LINE_H 32.0
#define FONT_SIZE 22.0
#define MAX_SIDE 40
#define DEFAULT_SIDE 15

typedef struct {
    GtkWidget *window;
    GtkWidget *spin_w;
    GtkWidget *spin_h;
    GtkWidget *chk_diag;
    GtkWidget *chk_back;
    GtkWidget *chk_solution;
    GtkWidget *text;
    GtkWidget *area;
    GtkWidget *status;
    GridgenUseCb use_cb;
    gpointer use_data;

    unsigned int seed;
    Grid *grid;
    int n_words;
    char words[GRIDGEN_MAX_WORDS][GRIDGEN_MAX_WORD_LEN + 1];
    GridgenWord places[GRIDGEN_MAX_WORDS];
} GenUI;

/* ---------- words and generation ---------- */

/* Splits the text box into normalized words (letters only, upper case). */
static void parse_words(GenUI *ui)
{
    GtkTextBuffer *buf = gtk_text_view_get_buffer(GTK_TEXT_VIEW(ui->text));
    GtkTextIter start, end;
    char *raw, *ascii;
    char token[GRIDGEN_MAX_WORD_LEN + 1];
    size_t t = 0;

    gtk_text_buffer_get_bounds(buf, &start, &end);
    raw = gtk_text_buffer_get_text(buf, &start, &end, FALSE);
    ascii = g_str_to_ascii(raw, NULL); /* "ÉTÉ" -> "ETE" */
    g_free(raw);

    ui->n_words = 0;
    for (const char *p = ascii;; p++)
    {
        int sep = *p == '\0' || *p == '\n' || *p == '\r' || *p == ' '
            || *p == '\t' || *p == ',' || *p == ';';

        if (!sep)
        {
            if (t + 1 < sizeof(token))
                token[t++] = *p;
        }
        else
        {
            token[t] = '\0';
            if (t > 0 && ui->n_words < GRIDGEN_MAX_WORDS
                && gridgen_normalize(token, ui->words[ui->n_words],
                    sizeof(ui->words[0])) > 0)
                ui->n_words++;
            t = 0;
        }
        if (*p == '\0')
            break;
    }
    g_free(ascii);
}

static void regenerate(GenUI *ui)
{
    const char *list[GRIDGEN_MAX_WORDS];
    int w = gtk_spin_button_get_value_as_int(GTK_SPIN_BUTTON(ui->spin_w));
    int h = gtk_spin_button_get_value_as_int(GTK_SPIN_BUTTON(ui->spin_h));
    int flags = 0;
    int placed = 0;
    char msg[128];

    parse_words(ui);
    for (int i = 0; i < ui->n_words; i++)
        list[i] = ui->words[i];
    if (gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(ui->chk_diag)))
        flags |= GRIDGEN_DIAGONALS;
    if (gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(ui->chk_back)))
        flags |= GRIDGEN_BACKWARDS;

    grid_free(ui->grid);
    ui->grid = gridgen_create(w, h, list, ui->n_words, flags, ui->seed,
        ui->places);
    for (int i = 0; ui->grid && i < ui->n_words; i++)
        placed += ui->places[i].placed;

    if (ui->n_words == placed)
        snprintf(msg, sizeof(msg), "%d word(s) placed", placed);
    else
        snprintf(msg, sizeof(msg),
            "%d of %d words placed (the others do not fit)", placed,
            ui->n_words);
    gtk_label_set_text(GTK_LABEL(ui->status), msg);
    gtk_widget_queue_draw(ui->area);
}

static void on_changed(GtkWidget *w __attribute__((unused)), gpointer data)
{
    regenerate((GenUI *)data);
}

static void on_shuffle(GtkWidget *w __attribute__((unused)), gpointer data)
{
    GenUI *ui = (GenUI *)data;

    ui->seed = ui->seed * 1664525u + 1013904223u;
    regenerate(ui);
}

static void on_solution_toggled(GtkWidget *w __attribute__((unused)),
    gpointer data)
{
    gtk_widget_queue_draw(((GenUI *)data)->area);
}

/* ---------- drawing (preview and export share the same code) ---------- */

static void set_font(cairo_t *cr, double size)
{
    cairo_select_font_face(cr, "Sans", CAIRO_FONT_SLANT_NORMAL,
        CAIRO_FONT_WEIGHT_NORMAL);
    cairo_set_font_size(cr, size);
}

/* Draws the whole picture (word list on the left, grid on the right, like
** the sample images) when draw is true; always returns its size. */
static void render(cairo_t *cr, const GenUI *ui, int solution, int draw,
    double *out_w, double *out_h)
{
    const Grid *g = ui->grid;
    double list_w = 0;
    int shown = 0;
    double grid_w, grid_h, list_h, total_h, gx, gy, ly;

    if (!g)
    {
        *out_w = *out_h = 1;
        return;
    }
    set_font(cr, FONT_SIZE);
    for (int i = 0; i < ui->n_words; i++)
    {
        cairo_text_extents_t e;

        if (!ui->places[i].placed)
            continue;
        cairo_text_extents(cr, ui->words[i], &e);
        if (e.x_advance > list_w)
            list_w = e.x_advance;
        shown++;
    }
    grid_w = g->width * CELL;
    grid_h = g->height * CELL;
    list_h = shown * LINE_H;
    total_h = (grid_h > list_h ? grid_h : list_h) + 2 * MARGIN;
    *out_w = 2 * MARGIN + grid_w + (shown ? list_w + LIST_GAP : 0);
    *out_h = total_h;
    if (!draw)
        return;

    gx = MARGIN + (shown ? list_w + LIST_GAP : 0);
    gy = (total_h - grid_h) / 2;
    ly = (total_h - list_h) / 2;

    cairo_set_source_rgb(cr, 1, 1, 1);
    cairo_paint(cr);

    /* word list */
    set_font(cr, FONT_SIZE);
    cairo_set_source_rgb(cr, 1.0, 0.27, 0.27);
    for (int i = 0, row = 0; i < ui->n_words; i++)
    {
        if (!ui->places[i].placed)
            continue;
        cairo_move_to(cr, MARGIN, ly + row * LINE_H + LINE_H * 0.75);
        cairo_show_text(cr, ui->words[i]);
        row++;
    }

    /* grid lines */
    cairo_set_source_rgb(cr, 0.4, 0.4, 1.0);
    cairo_set_line_width(cr, 1.0);
    for (int x = 0; x <= g->width; x++)
    {
        cairo_move_to(cr, gx + x * CELL + 0.5, gy);
        cairo_line_to(cr, gx + x * CELL + 0.5, gy + grid_h);
    }
    for (int y = 0; y <= g->height; y++)
    {
        cairo_move_to(cr, gx, gy + y * CELL + 0.5);
        cairo_line_to(cr, gx + grid_w, gy + y * CELL + 0.5);
    }
    cairo_stroke(cr);

    /* solution, under the letters */
    if (solution)
    {
        cairo_set_source_rgba(cr, 1.0, 0.8, 0.0, 0.5);
        cairo_set_line_width(cr, CELL * 0.7);
        cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
        for (int i = 0; i < ui->n_words; i++)
        {
            const GridgenWord *p = &ui->places[i];

            if (!p->placed)
                continue;
            cairo_move_to(cr, gx + (p->x0 + 0.5) * CELL,
                gy + (p->y0 + 0.5) * CELL);
            cairo_line_to(cr, gx + (p->x1 + 0.5) * CELL,
                gy + (p->y1 + 0.5) * CELL);
            cairo_stroke(cr);
        }
    }

    /* letters */
    set_font(cr, FONT_SIZE);
    cairo_set_source_rgb(cr, 0, 0, 0);
    for (int y = 0; y < g->height; y++)
        for (int x = 0; x < g->width; x++)
        {
            char s[2] = { grid_at(g, x, y), '\0' };
            cairo_text_extents_t e;

            cairo_text_extents(cr, s, &e);
            cairo_move_to(cr,
                gx + (x + 0.5) * CELL - e.x_bearing - e.width / 2,
                gy + (y + 0.5) * CELL - e.y_bearing - e.height / 2);
            cairo_show_text(cr, s);
        }
}

static gboolean on_draw(GtkWidget *widget, cairo_t *cr, gpointer data)
{
    const GenUI *ui = (const GenUI *)data;
    int aw = gtk_widget_get_allocated_width(widget);
    int ah = gtk_widget_get_allocated_height(widget);
    double w, h, scale;

    render(cr, ui, 0, 0, &w, &h);
    scale = fmin(aw / w, ah / h);
    cairo_translate(cr, (aw - w * scale) / 2, (ah - h * scale) / 2);
    cairo_scale(cr, scale, scale);
    cairo_save(cr);
    cairo_rectangle(cr, 0, 0, w, h);
    cairo_clip(cr);
    render(cr, ui, gtk_toggle_button_get_active(
        GTK_TOGGLE_BUTTON(ui->chk_solution)), 1, &w, &h);
    cairo_restore(cr);
    return FALSE;
}

/* ---------- saving ---------- */

static int write_png(const GenUI *ui, const char *path, int solution)
{
    cairo_surface_t *surf;
    cairo_t *cr;
    double w, h;
    int ok;

    if (!ui->grid)
        return -1;
    surf = cairo_image_surface_create(CAIRO_FORMAT_RGB24, 1, 1);
    cr = cairo_create(surf);
    render(cr, ui, solution, 0, &w, &h);
    cairo_destroy(cr);
    cairo_surface_destroy(surf);

    surf = cairo_image_surface_create(CAIRO_FORMAT_RGB24, (int)ceil(w),
        (int)ceil(h));
    cr = cairo_create(surf);
    render(cr, ui, solution, 1, &w, &h);
    cairo_destroy(cr);
    ok = cairo_surface_write_to_png(surf, path) == CAIRO_STATUS_SUCCESS;
    cairo_surface_destroy(surf);
    return ok ? 0 : -1;
}

/* One grid line per line: the format read by ./solver and ./ocr solve. */
static int write_txt(const GenUI *ui, const char *path)
{
    FILE *f = ui->grid ? fopen(path, "w") : NULL;

    if (!f)
        return -1;
    for (int y = 0; y < ui->grid->height; y++)
    {
        for (int x = 0; x < ui->grid->width; x++)
            fputc(grid_at(ui->grid, x, y), f);
        fputc('\n', f);
    }
    return fclose(f) == 0 ? 0 : -1;
}

static void message(GenUI *ui, GtkMessageType type, const char *text)
{
    GtkWidget *d = gtk_message_dialog_new(GTK_WINDOW(ui->window),
        GTK_DIALOG_MODAL, type, GTK_BUTTONS_CLOSE, "%s", text);

    gtk_dialog_run(GTK_DIALOG(d));
    gtk_widget_destroy(d);
}

/* Asks for a file name; returns a newly allocated path or NULL. */
static char *ask_save_path(GenUI *ui, const char *title, const char *name)
{
    GtkWidget *d = gtk_file_chooser_dialog_new(title, GTK_WINDOW(ui->window),
        GTK_FILE_CHOOSER_ACTION_SAVE, "_Cancel", GTK_RESPONSE_CANCEL,
        "_Save", GTK_RESPONSE_ACCEPT, NULL);
    char *path = NULL;

    gtk_file_chooser_set_do_overwrite_confirmation(GTK_FILE_CHOOSER(d), TRUE);
    gtk_file_chooser_set_current_name(GTK_FILE_CHOOSER(d), name);
    if (gtk_dialog_run(GTK_DIALOG(d)) == GTK_RESPONSE_ACCEPT)
        path = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(d));
    gtk_widget_destroy(d);
    return path;
}

static void on_save_png(GtkWidget *w __attribute__((unused)), gpointer data)
{
    GenUI *ui = (GenUI *)data;
    char *path = ask_save_path(ui, "Save grid image", "grid.png");

    if (!path)
        return;
    if (write_png(ui, path, gtk_toggle_button_get_active(
        GTK_TOGGLE_BUTTON(ui->chk_solution))) != 0)
        message(ui, GTK_MESSAGE_ERROR, "Cannot save the image.");
    g_free(path);
}

static void on_save_txt(GtkWidget *w __attribute__((unused)), gpointer data)
{
    GenUI *ui = (GenUI *)data;
    char *path = ask_save_path(ui, "Save grid as text", "grid.txt");

    if (!path)
        return;
    if (write_txt(ui, path) != 0)
        message(ui, GTK_MESSAGE_ERROR, "Cannot save the text file.");
    g_free(path);
}

static void on_use(GtkWidget *w __attribute__((unused)), gpointer data)
{
    GenUI *ui = (GenUI *)data;
    char *path = g_build_filename(g_get_tmp_dir(), "ocr_created_grid.png",
        NULL);

    /* never with the solution: it would hide letters from the OCR */
    if (write_png(ui, path, 0) != 0)
        message(ui, GTK_MESSAGE_ERROR, "Cannot write the image.");
    else if (ui->use_cb)
    {
        ui->use_cb(path, ui->use_data);
        gtk_widget_destroy(ui->window);
    }
    g_free(path);
}

static void on_close(GtkWidget *w __attribute__((unused)), gpointer data)
{
    gtk_widget_destroy(((GenUI *)data)->window);
}

static void on_destroy(GtkWidget *w __attribute__((unused)), gpointer data)
{
    GenUI *ui = (GenUI *)data;

    grid_free(ui->grid);
    g_free(ui);
}

/* ---------- window ---------- */

static GtkWidget *labeled_spin(GtkWidget *box, const char *label,
    int value, GtkWidget **spin)
{
    GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);

    *spin = gtk_spin_button_new_with_range(3, MAX_SIDE, 1);
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(*spin), value);
    gtk_box_pack_start(GTK_BOX(row), gtk_label_new(label), FALSE, FALSE, 0);
    gtk_box_pack_end(GTK_BOX(row), *spin, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(box), row, FALSE, FALSE, 0);
    return row;
}

static GtkWidget *action_button(GtkWidget *box, const char *label,
    GCallback cb, GenUI *ui)
{
    GtkWidget *b = gtk_button_new_with_label(label);

    g_signal_connect(b, "clicked", cb, ui);
    gtk_box_pack_start(GTK_BOX(box), b, FALSE, FALSE, 0);
    return b;
}

void gridgen_ui_open(GtkWindow *parent, GridgenUseCb use_cb,
    gpointer user_data)
{
    GenUI *ui = g_malloc0(sizeof(GenUI));
    GtkWidget *root, *side, *scroll, *buttons;

    ui->use_cb = use_cb;
    ui->use_data = user_data;
    ui->seed = (unsigned int)g_get_monotonic_time() | 1u;

    ui->window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_window_set_title(GTK_WINDOW(ui->window), "Grid creator");
    gtk_window_set_default_size(GTK_WINDOW(ui->window), 900, 600);
    gtk_window_set_transient_for(GTK_WINDOW(ui->window), parent);
    gtk_container_set_border_width(GTK_CONTAINER(ui->window), 10);

    root = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    gtk_container_add(GTK_CONTAINER(ui->window), root);

    side = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_widget_set_size_request(side, 240, -1);
    gtk_box_pack_start(GTK_BOX(root), side, FALSE, FALSE, 0);

    labeled_spin(side, "Width (letters)", DEFAULT_SIDE, &ui->spin_w);
    labeled_spin(side, "Height (letters)", DEFAULT_SIDE, &ui->spin_h);

    ui->chk_diag = gtk_check_button_new_with_label("Diagonal words");
    ui->chk_back = gtk_check_button_new_with_label("Backwards words");
    ui->chk_solution = gtk_check_button_new_with_label("Show solution");
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(ui->chk_diag), TRUE);
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(ui->chk_back), TRUE);
    gtk_box_pack_start(GTK_BOX(side), ui->chk_diag, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(side), ui->chk_back, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(side), ui->chk_solution, FALSE, FALSE, 0);

    gtk_box_pack_start(GTK_BOX(side),
        gtk_label_new("Words (one per line)"), FALSE, FALSE, 0);
    ui->text = gtk_text_view_new();
    gtk_text_buffer_set_text(gtk_text_view_get_buffer(
        GTK_TEXT_VIEW(ui->text)), "OCR\nGRID\nWORD\nSEARCH\nLETTER\n", -1);
    scroll = gtk_scrolled_window_new(NULL, NULL);
    gtk_container_add(GTK_CONTAINER(scroll), ui->text);
    gtk_box_pack_start(GTK_BOX(side), scroll, TRUE, TRUE, 0);

    ui->status = gtk_label_new("");
    gtk_label_set_xalign(GTK_LABEL(ui->status), 0);
    gtk_label_set_line_wrap(GTK_LABEL(ui->status), TRUE);
    gtk_box_pack_start(GTK_BOX(side), ui->status, FALSE, FALSE, 0);

    buttons = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    gtk_box_pack_start(GTK_BOX(side), buttons, FALSE, FALSE, 0);
    action_button(buttons, "Shuffle letters", G_CALLBACK(on_shuffle), ui);
    action_button(buttons, "Save image (PNG)...", G_CALLBACK(on_save_png), ui);
    action_button(buttons, "Save text...", G_CALLBACK(on_save_txt), ui);
    action_button(buttons, "Use in app", G_CALLBACK(on_use), ui);
    action_button(buttons, "Close", G_CALLBACK(on_close), ui);

    ui->area = gtk_drawing_area_new();
    gtk_widget_set_size_request(ui->area, 300, 300);
    gtk_box_pack_start(GTK_BOX(root), ui->area, TRUE, TRUE, 0);
    g_signal_connect(ui->area, "draw", G_CALLBACK(on_draw), ui);

    g_signal_connect(ui->spin_w, "value-changed", G_CALLBACK(on_changed), ui);
    g_signal_connect(ui->spin_h, "value-changed", G_CALLBACK(on_changed), ui);
    g_signal_connect(ui->chk_diag, "toggled", G_CALLBACK(on_changed), ui);
    g_signal_connect(ui->chk_back, "toggled", G_CALLBACK(on_changed), ui);
    g_signal_connect(ui->chk_solution, "toggled",
        G_CALLBACK(on_solution_toggled), ui);
    g_signal_connect(gtk_text_view_get_buffer(GTK_TEXT_VIEW(ui->text)),
        "changed", G_CALLBACK(on_changed), ui);
    g_signal_connect(ui->window, "destroy", G_CALLBACK(on_destroy), ui);

    regenerate(ui);
    gtk_widget_show_all(ui->window);
}
