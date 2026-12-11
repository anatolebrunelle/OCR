#ifndef GRIDGEN_UI_H
#define GRIDGEN_UI_H

#include <gtk/gtk.h>

/* Called when the user picks "Use in app": png_path is a freshly written
** image of the grid (without the solution), ready for the OCR pipeline. */
typedef void (*GridgenUseCb)(const char *png_path, gpointer user_data);

/* Opens the grid creator window (live preview, save as image or text). */
void gridgen_ui_open(GtkWindow *parent, GridgenUseCb use_cb,
    gpointer user_data);

#endif
