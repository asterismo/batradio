/* equalizer.c - el ecualizador gráfico de 10 bandas
 *
 * Copyright (C) 2026 Santiago Roland Alvarez (@asterismo)
 * Licencia: GNU GPL v3 o posterior. Ver COPYING.
 *
 * Diez barritas verticales (de 30 Hz a 16 kHz, ±12 dB) sobre el
 * equalizer-10bands de GStreamer, una casilla para prenderlo y apagarlo y
 * los ajustes de siempre (Rock, Jazz, Voz…). Se guarda en batradio.conf.
 */
#include <string.h>
#include "batradio.h"

typedef struct {
    const char *name;     /* se traduce al mostrarlo */
    double      db[EQ_BANDS];
} Preset;

static const Preset presets[] = {
    { N_("Flat"),        {  0,  0,  0,  0,  0,  0,  0,  0,  0,  0 } },
    { N_("Rock"),        {  5,  4,  3,  1, -1, -1,  1,  3,  4,  5 } },
    { N_("Pop"),         { -1,  1,  3,  4,  3,  0, -1, -1,  1,  2 } },
    { N_("Jazz"),        {  3,  2,  1,  2, -1, -1,  0,  1,  2,  3 } },
    { N_("Classical"),   {  4,  3,  2,  1, -1, -1,  0,  2,  3,  4 } },
    { N_("Electronic"),  {  6,  5,  2,  0, -2,  1,  0,  1,  4,  5 } },
    { N_("Voice"),       { -3, -2,  0,  2,  4,  4,  3,  2,  0, -2 } },
    { N_("More Bass"),   {  7,  6,  4,  2,  0,  0,  0,  0,  0,  0 } },
    { N_("More Treble"), {  0,  0,  0,  0,  0,  1,  2,  4,  6,  7 } },
    { N_("Loudness"),    {  6,  4,  1,  0, -1,  0,  0,  1,  4,  5 } },
};

static const char *freqs[EQ_BANDS] = { "30", "60", "120", "250", "500", "1k", "2k", "4k", "8k", "16k" };

static Player    *player;
static GtkWidget *scales[EQ_BANDS], *combo, *check;
static gboolean   syncing;

void
eq_apply(Player *p)
{
    int i;

    for (i = 0; i < EQ_BANDS; i++)
        player_set_eq_band(p, i, prefs.eq_on ? prefs.eq[i] : 0);
}

static int
preset_index(void)
{
    int i, b;

    for (i = 0; i < (int)G_N_ELEMENTS(presets); i++) {
        for (b = 0; b < EQ_BANDS; b++)
            if (presets[i].db[b] != prefs.eq[b])
                break;
        if (b == EQ_BANDS)
            return i;
    }
    return -1;
}

static void
sync_combo(void)
{
    int i = preset_index();

    syncing = TRUE;
    /* el último renglón es «Personalizado» */
    gtk_combo_box_set_active(GTK_COMBO_BOX(combo), i >= 0 ? i : (int)G_N_ELEMENTS(presets));
    syncing = FALSE;
}

static void
on_scale(GtkRange *r, gpointer data)
{
    int b = GPOINTER_TO_INT(data);

    if (syncing)
        return;
    prefs.eq[b] = gtk_range_get_value(r);
    eq_apply(player);
    sync_combo();
}

static char *
format_db(GtkScale *s, double v, gpointer data)
{
    return g_strdup_printf("%+.0f dB", v);
}

/* doble clic en una banda: a cero */
static gboolean
on_scale_press(GtkWidget *scale, GdkEventButton *ev, gpointer data)
{
    if (ev->type == GDK_2BUTTON_PRESS && ev->button == 1) {
        gtk_range_set_value(GTK_RANGE(scale), 0);
        return TRUE;
    }
    return FALSE;
}

static void
on_combo(GtkComboBox *c, gpointer data)
{
    int i = gtk_combo_box_get_active(c), b;

    if (syncing || i < 0 || i >= (int)G_N_ELEMENTS(presets))
        return;
    syncing = TRUE;
    for (b = 0; b < EQ_BANDS; b++) {
        prefs.eq[b] = presets[i].db[b];
        gtk_range_set_value(GTK_RANGE(scales[b]), prefs.eq[b]);
    }
    syncing = FALSE;
    eq_apply(player);
}

static void
sync_sensitive(void)
{
    int b;

    for (b = 0; b < EQ_BANDS; b++)
        gtk_widget_set_sensitive(scales[b], prefs.eq_on);
    gtk_widget_set_sensitive(combo, prefs.eq_on);
}

static void
on_check(GtkToggleButton *t, gpointer data)
{
    prefs.eq_on = gtk_toggle_button_get_active(t);
    sync_sensitive();
    eq_apply(player);
}

GtkWidget *
eq_panel_new(Player *p)
{
    GtkWidget *frame, *vbox, *top, *bands, *col, *l, *scale_box, *marks;
    int        i;

    player = p;
    frame = gtk_frame_new(NULL);
    gtk_frame_set_shadow_type(GTK_FRAME(frame), GTK_SHADOW_ETCHED_IN);
    vbox = gtk_vbox_new(FALSE, 4);
    gtk_container_set_border_width(GTK_CONTAINER(vbox), 6);

    top = gtk_hbox_new(FALSE, 6);
    check = gtk_check_button_new_with_mnemonic(_("_Equalizer"));
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(check), prefs.eq_on);
    g_signal_connect(check, "toggled", G_CALLBACK(on_check), NULL);
    combo = gtk_combo_box_new_text();
    for (i = 0; i < (int)G_N_ELEMENTS(presets); i++)
        gtk_combo_box_append_text(GTK_COMBO_BOX(combo), _(presets[i].name));
    gtk_combo_box_append_text(GTK_COMBO_BOX(combo), _("Custom"));
    gtk_widget_set_tooltip_text(combo, _("Ready-made settings; moving a band makes it Custom"));
    g_signal_connect(combo, "changed", G_CALLBACK(on_combo), NULL);
    gtk_box_pack_start(GTK_BOX(top), check, FALSE, FALSE, 0);
    gtk_box_pack_end(GTK_BOX(top), combo, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(vbox), top, FALSE, FALSE, 0);

    bands = gtk_hbox_new(TRUE, 0);
    scale_box = gtk_hbox_new(FALSE, 2);
    /* la escala, a la izquierda */
    marks = gtk_vbox_new(TRUE, 0);
    l = gtk_label_new(NULL);
    gtk_label_set_markup(GTK_LABEL(l), "<small>+12</small>");
    gtk_misc_set_alignment(GTK_MISC(l), 1, 0);
    gtk_box_pack_start(GTK_BOX(marks), l, TRUE, TRUE, 0);
    l = gtk_label_new(NULL);
    gtk_label_set_markup(GTK_LABEL(l), "<small>0</small>");
    gtk_misc_set_alignment(GTK_MISC(l), 1, .5);
    gtk_box_pack_start(GTK_BOX(marks), l, TRUE, TRUE, 0);
    l = gtk_label_new(NULL);
    gtk_label_set_markup(GTK_LABEL(l), "<small>−12</small>");
    gtk_misc_set_alignment(GTK_MISC(l), 1, 1);
    gtk_box_pack_start(GTK_BOX(marks), l, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(scale_box), marks, FALSE, FALSE, 0);

    for (i = 0; i < EQ_BANDS; i++) {
        char *tip;
        col = gtk_vbox_new(FALSE, 0);
        scales[i] = gtk_vscale_new_with_range(-12, 12, 1);
        gtk_range_set_inverted(GTK_RANGE(scales[i]), TRUE);   /* arriba, más */
        gtk_range_set_increments(GTK_RANGE(scales[i]), 1, 3);
        gtk_scale_set_draw_value(GTK_SCALE(scales[i]), FALSE);
        gtk_scale_add_mark(GTK_SCALE(scales[i]), 0, GTK_POS_LEFT, NULL);
        gtk_range_set_value(GTK_RANGE(scales[i]), CLAMP(prefs.eq[i], -12, 12));
        gtk_widget_set_size_request(scales[i], -1, 92);
        gtk_widget_set_can_focus(scales[i], FALSE);
        tip = g_strdup_printf(_("%s Hz (double click: back to 0)"), freqs[i]);
        gtk_widget_set_tooltip_text(scales[i], tip);
        g_free(tip);
        g_signal_connect(scales[i], "value-changed", G_CALLBACK(on_scale), GINT_TO_POINTER(i));
        g_signal_connect(scales[i], "format-value", G_CALLBACK(format_db), NULL);
        g_signal_connect(scales[i], "button-press-event", G_CALLBACK(on_scale_press), NULL);
        l = gtk_label_new(NULL);
        tip = g_strdup_printf("<small>%s</small>", freqs[i]);
        gtk_label_set_markup(GTK_LABEL(l), tip);
        g_free(tip);
        gtk_box_pack_start(GTK_BOX(col), scales[i], TRUE, TRUE, 0);
        gtk_box_pack_start(GTK_BOX(col), l, FALSE, FALSE, 0);
        gtk_box_pack_start(GTK_BOX(bands), col, TRUE, TRUE, 0);
    }
    gtk_box_pack_start(GTK_BOX(scale_box), bands, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(vbox), scale_box, TRUE, TRUE, 0);
    gtk_container_add(GTK_CONTAINER(frame), vbox);

    if (!player_has_eq(p)) {   /* sin equalizer-10bands (gst-plugins-good) */
        gtk_widget_set_sensitive(vbox, FALSE);
        gtk_widget_set_tooltip_text(frame, _("GStreamer has no equalizer-10bands (gst-plugins-good)"));
    }
    sync_combo();
    sync_sensitive();
    eq_apply(p);
    return frame;
}

