#ifndef DEMOS_UI_H
#define DEMOS_UI_H

#include <gtk/gtk.h>

/* What the demos need from the application. */
typedef struct {
    /* image currently opened in the app, or NULL */
    const char *(*image_path)(gpointer data);
    /* rotation chosen with the slider (degrees, positive = counterclockwise) */
    double (*angle)(gpointer data);
    /* shows a PNG produced by a demo in the "After" pane */
    void (*show_result)(const char *png_path, gpointer data);
    gpointer data;
} DemoHost;

/* Builds the hidden panel of demo buttons. Put the returned revealer in the
** window; *toggle_out is the button (to put in the toolbar) that slides it in
** and out. Every demo is the matching program of the Makefile, run from the
** application with its output shown in a log window. */
GtkWidget *demos_ui_new(GtkWindow *parent, const DemoHost *host,
    GtkWidget **toggle_out);

#endif
