/* spectrum.c - las barritas, como el analizador de un equipo hi-fi viejo
 *
 * Copyright (C) 2026 Santiago Roland Alvarez (@asterismo)
 * Licencia: GNU GPL v3 o posterior. Ver COPYING.
 *
 * Un fondo negro, barras hechas de segmentos (verdes, amarillos arriba y
 * rojos en la punta), los segmentos apagados apenas encendidos, como un
 * display fluorescente, y el pico de cada barra que queda un rato arriba
 * y después cae despacio. Los datos vienen de spectrum (GStreamer), unas
 * 20 veces por segundo; la caída la anima un reloj propio, que se apaga
 * cuando todo quedó en cero.
 */
#include <string.h>
#include <math.h>
#include "batradio.h"

#define DB_FLOOR  -66.0     /* lo que queda en cero */
#define DB_TOP    -6.0      /* lo que llena la barra */
#define FALL      0.045     /* lo que baja la barra en cada cuadro */
#define PEAK_HOLD 14        /* cuadros que el pico queda quieto */
#define PEAK_FALL 0.018
#define FRAME_MS  40

typedef struct {
    int     n;
    double  level[PLAYER_BARS];
    double  peak[PLAYER_BARS];
    int     hold[PLAYER_BARS];
    guint   timer;
} Spec;

static const char *labels[] = { "32", "125", "500", "2k", "8k", "16k" };

static Spec *
get(GtkWidget *w)
{
    return g_object_get_data(G_OBJECT(w), "spec");
}

static gboolean
tick(gpointer data)
{
    GtkWidget *w = data;
    Spec      *s = get(w);
    gboolean   any = FALSE;
    int        i;

    for (i = 0; i < s->n; i++) {
        s->level[i] = MAX(0, s->level[i] - FALL);
        if (s->hold[i] > 0)
            s->hold[i]--;
        else
            s->peak[i] = MAX(s->level[i], s->peak[i] - PEAK_FALL);
        if (s->level[i] > 0 || s->peak[i] > 0)
            any = TRUE;
    }
    gtk_widget_queue_draw(w);
    if (!any)
        s->timer = 0;
    return any;
}

static void
run(GtkWidget *w)
{
    Spec *s = get(w);
    if (!s->timer)
        s->timer = g_timeout_add(FRAME_MS, tick, w);
}

void
spectrum_push(GtkWidget *w, const float *db, int n)
{
    Spec *s = get(w);
    int   i;

    if (!s)
        return;
    s->n = MIN(n, PLAYER_BARS);
    for (i = 0; i < s->n; i++) {
        double v = CLAMP((db[i] - DB_FLOOR) / (DB_TOP - DB_FLOOR), 0, 1);
        if (v > s->level[i])
            s->level[i] = v;               /* sube enseguida, baja despacio */
        if (v >= s->peak[i]) {
            s->peak[i] = v;
            s->hold[i] = PEAK_HOLD;
        }
    }
    run(w);
}

static void
rounded(cairo_t *cr, double x, double y, double w, double h, double r)
{
    cairo_new_sub_path(cr);
    cairo_arc(cr, x + w - r, y + r, r, -M_PI / 2, 0);
    cairo_arc(cr, x + w - r, y + h - r, r, 0, M_PI / 2);
    cairo_arc(cr, x + r, y + h - r, r, M_PI / 2, M_PI);
    cairo_arc(cr, x + r, y + r, r, M_PI, 3 * M_PI / 2);
    cairo_close_path(cr);
}

/* el color del segmento según la altura: verde, amarillo, rojo */
static void
seg_color(cairo_t *cr, double f, double alpha)
{
    if (f > .86)
        cairo_set_source_rgba(cr, .98, .27, .2, alpha);
    else if (f > .64)
        cairo_set_source_rgba(cr, .98, .82, .2, alpha);
    else
        cairo_set_source_rgba(cr, .25, .9, .4, alpha);
}

static gboolean
on_expose(GtkWidget *w, GdkEventExpose *ev, gpointer data)
{
    Spec          *s = get(w);
    GtkAllocation  a;
    cairo_t       *cr = gdk_cairo_create(gtk_widget_get_window(w));
    cairo_pattern_t *bg;
    double         pad = 7, lab = 11, x0, y0, bw, bh, gap, segh = 3, sgap = 1.2;
    int            n = s->n ? s->n : PLAYER_BARS, i, k, nseg;

    gtk_widget_get_allocation(w, &a);
    /* el marco: negro, con un borde que brilla arriba */
    rounded(cr, .5, .5, a.width - 1, a.height - 1, 4);
    bg = cairo_pattern_create_linear(0, 0, 0, a.height);
    cairo_pattern_add_color_stop_rgb(bg, 0, .09, .11, .1);
    cairo_pattern_add_color_stop_rgb(bg, 1, .02, .03, .02);
    cairo_set_source(cr, bg);
    cairo_fill_preserve(cr);
    cairo_pattern_destroy(bg);
    cairo_set_source_rgb(cr, .45, .47, .46);
    cairo_set_line_width(cr, 1);
    cairo_stroke(cr);

    x0 = pad;
    y0 = pad;
    bh = a.height - 2 * pad - lab;
    gap = MAX(2, (a.width - 2 * pad) / n * .22);
    bw = ((a.width - 2 * pad) - gap * (n - 1)) / n;
    if (bh < 8 || bw < 1) {
        cairo_destroy(cr);
        return TRUE;
    }
    nseg = MAX(4, (int)((bh + sgap) / (segh + sgap)));
    segh = (bh - sgap * (nseg - 1)) / nseg;

    for (i = 0; i < n; i++) {
        double x = x0 + i * (bw + gap);
        int    lit = (int)lround(s->level[i] * nseg);
        int    pk = (int)lround(s->peak[i] * nseg);
        for (k = 0; k < nseg; k++) {
            double y = y0 + bh - (k + 1) * segh - k * sgap;
            double f = (k + .5) / nseg;
            seg_color(cr, f, k < lit ? 1 : (k == pk - 1 && pk > 0 ? .95 : .1));
            cairo_rectangle(cr, x, y, bw, segh);
            cairo_fill(cr);
        }
    }

    /* las frecuencias, abajo */
    cairo_select_font_face(cr, "Sans", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL);
    cairo_set_font_size(cr, 8);
    cairo_set_source_rgb(cr, .55, .62, .58);
    for (i = 0; i < (int)G_N_ELEMENTS(labels); i++) {
        double f = (double)i / (G_N_ELEMENTS(labels) - 1);
        double x = x0 + f * (a.width - 2 * pad - bw) + bw / 2;
        cairo_text_extents_t te;
        cairo_text_extents(cr, labels[i], &te);
        cairo_move_to(cr, CLAMP(x - te.width / 2, pad, a.width - pad - te.width), a.height - pad + 1);
        cairo_show_text(cr, labels[i]);
    }
    cairo_destroy(cr);
    return TRUE;
}

static void
on_destroy(GtkWidget *w, gpointer data)
{
    Spec *s = get(w);
    if (s && s->timer)
        g_source_remove(s->timer);
    if (s)
        s->timer = 0;
}

GtkWidget *
spectrum_new(void)
{
    GtkWidget *w = gtk_drawing_area_new();
    Spec      *s = g_new0(Spec, 1);

    s->n = PLAYER_BARS;
    g_object_set_data_full(G_OBJECT(w), "spec", s, g_free);
    gtk_widget_set_size_request(w, 200, 60);
    g_signal_connect(w, "expose-event", G_CALLBACK(on_expose), NULL);
    g_signal_connect(w, "destroy", G_CALLBACK(on_destroy), NULL);
    gtk_widget_set_tooltip_text(w, _("Spectrum of what is playing (View → Spectrum turns it off)"));
    return w;
}
