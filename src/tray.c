/* tray.c - BatRadio en la bandeja del sistema
 *
 * Copyright (C) 2026 Santiago Roland Alvarez (@asterismo)
 * Licencia: GNU GPL v3 o posterior. Ver COPYING.
 *
 * GtkStatusIcon (el protocolo de bandeja de freedesktop.org, el que usan el
 * panel de XFCE, LXDE, MATE, fbpanel, stalonetray, wmsystemtray…).
 *
 *   clic          mostrar o esconder la ventana
 *   clic del medio escuchar o parar
 *   rueda         volumen
 *   clic derecho  el menú: lo que suena, escuchar/parar, anterior,
 *                 siguiente, silencio, grabar, las radios (por estilo),
 *                 buscar en internet, mostrar BatRadio y salir
 *
 * Los renglones del menú son las mismas acciones de la ventana
 * (gtk_action_create_menu_item), así que dicen y hacen lo mismo que el
 * menú de arriba: Escuchar pasa a Parar, Silencio y Grabar llevan su tilde.
 *
 * El ícono se ve en color mientras suena y apagado (gris) si está parada.
 */
#include <string.h>
#include "batradio.h"

static struct {
    GtkStatusIcon *icon;
    GtkWidget     *menu;
    GdkPixbuf     *on, *off;   /* en color y apagado, del tamaño de la bandeja */
    int            size;
    gboolean       active;
    char          *station, *title;
} T;

static void
set_pixbuf(void)
{
    GdkPixbuf *pb = T.active ? T.on : T.off;

    if (pb)
        gtk_status_icon_set_from_pixbuf(T.icon, pb);
    else
        gtk_status_icon_set_from_icon_name(T.icon, BAT_APP);
}

/* El ícono del tamaño que pide la bandeja, y su versión apagada */
static gboolean
on_size_changed(GtkStatusIcon *icon, int size, gpointer data)
{
    GdkPixbuf *pb;

    if (size <= 0 || size == T.size)
        return FALSE;
    pb = gtk_icon_theme_load_icon(gtk_icon_theme_get_default(), BAT_APP, size,
                                  GTK_ICON_LOOKUP_FORCE_SIZE, NULL);
    if (!pb)
        return FALSE;
    g_clear_object(&T.on);
    g_clear_object(&T.off);
    T.on = pb;
    T.off = gdk_pixbuf_copy(pb);
    gdk_pixbuf_saturate_and_pixelate(T.on, T.off, 0.0, FALSE);
    {   /* y un poco transparente */
        int     w = gdk_pixbuf_get_width(T.off), h = gdk_pixbuf_get_height(T.off);
        int     rs = gdk_pixbuf_get_rowstride(T.off), x, y;
        guchar *px = gdk_pixbuf_get_pixels(T.off);
        if (gdk_pixbuf_get_has_alpha(T.off))
            for (y = 0; y < h; y++)
                for (x = 0; x < w; x++)
                    px[y * rs + x * 4 + 3] = px[y * rs + x * 4 + 3] * 3 / 4;
    }
    T.size = size;
    set_pixbuf();
    return TRUE;
}

static void
set_tooltip(const char *state)
{
    GString *s = g_string_new(NULL);
    char    *e;

    e = g_markup_escape_text(T.station ? T.station : BAT_NAME, -1);
    g_string_append_printf(s, "<b>%s</b>", e);
    g_free(e);
    if (T.title) {
        e = g_markup_escape_text(T.title, -1);
        g_string_append_printf(s, "\n%s", e);
        g_free(e);
    }
    if (state) {
        e = g_markup_escape_text(state, -1);
        g_string_append_printf(s, "\n<small>%s</small>", e);
        g_free(e);
    }
    gtk_status_icon_set_tooltip_markup(T.icon, s->str);
    g_string_free(s, TRUE);
}

void
tray_update(const char *station, const char *title, const char *state, gboolean active,
            gboolean recording)
{
    char *st = NULL;

    if (!T.icon)
        return;
    g_free(T.station);
    g_free(T.title);
    T.station = g_strdup(station);
    T.title = g_strdup(title);
    if (recording)
        st = g_strdup_printf(_("%s · recording"), state);
    set_tooltip(st ? st : state);
    g_free(st);
    if (T.active != active) {
        T.active = active;
        set_pixbuf();
    }
}

/* ---- el menú --------------------------------------------------------- */

static void
on_station(GtkMenuItem *mi, gpointer data)
{
    bat_play_uri(g_object_get_data(G_OBJECT(mi), "uri"));
}

static GtkWidget *
station_item(const char *name, const char *uri, gboolean current)
{
    GtkWidget *mi = gtk_menu_item_new_with_label(name);

    if (current) {   /* la que suena, en negrita */
        char *m = g_markup_printf_escaped("<b>%s</b>", name);
        gtk_label_set_markup(GTK_LABEL(gtk_bin_get_child(GTK_BIN(mi))), m);
        g_free(m);
    }
    g_object_set_data_full(G_OBJECT(mi), "uri", g_strdup(uri), g_free);
    g_signal_connect(mi, "activate", G_CALLBACK(on_station), NULL);
    return mi;
}

/* Radios ▸ con un submenú por estilo (si hay más de uno), en el orden de la lista */
static GtkWidget *
stations_menu(void)
{
    GtkTreeModel *m = bat_stations();
    GtkWidget    *menu = gtk_menu_new();
    GHashTable   *subs = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    GPtrArray    *order = g_ptr_array_new_with_free_func(g_free);
    GtkTreeIter   it;
    gboolean      valid = gtk_tree_model_get_iter_first(m, &it);
    const char   *cur = bat_current_uri();
    guint         i;
    int           n = 0;

    while (valid) {   /* primero, cuántos estilos hay */
        char *g;
        gtk_tree_model_get(m, &it, ST_GENRE, &g, -1);
        if (!g_hash_table_contains(subs, g ? g : "")) {
            g_hash_table_insert(subs, g_strdup(g ? g : ""), NULL);
            g_ptr_array_add(order, g_strdup(g ? g : ""));
        }
        g_free(g);
        n++;
        valid = gtk_tree_model_iter_next(m, &it);
    }
    if (order->len > 1)
        for (i = 0; i < order->len; i++) {
            const char *g = order->pdata[i];
            GtkWidget  *sub = gtk_menu_new();
            GtkWidget  *mi = gtk_menu_item_new_with_label(*g ? g : _("No style"));
            gtk_menu_item_set_submenu(GTK_MENU_ITEM(mi), sub);
            gtk_menu_shell_append(GTK_MENU_SHELL(menu), mi);
            g_hash_table_insert(subs, g_strdup(g), sub);
        }
    valid = gtk_tree_model_get_iter_first(m, &it);
    while (valid) {
        char      *name, *uri, *g;
        GtkWidget *sub;
        gtk_tree_model_get(m, &it, ST_NAME, &name, ST_URI, &uri, ST_GENRE, &g, -1);
        sub = order->len > 1 ? g_hash_table_lookup(subs, g ? g : "") : menu;
        gtk_menu_shell_append(GTK_MENU_SHELL(sub),
                              station_item(name && *name ? name : uri, uri, g_strcmp0(uri, cur) == 0));
        if (order->len > 1 && g_strcmp0(uri, cur) == 0) {   /* su estilo, en negrita */
            GtkWidget *parent = gtk_menu_get_attach_widget(GTK_MENU(sub));
            char      *mk = g_markup_printf_escaped("<b>%s</b>", g && *g ? g : _("No style"));
            gtk_label_set_markup(GTK_LABEL(gtk_bin_get_child(GTK_BIN(parent))), mk);
            g_free(mk);
        }
        g_free(name);
        g_free(uri);
        g_free(g);
        valid = gtk_tree_model_iter_next(m, &it);
    }
    if (!n) {
        GtkWidget *mi = gtk_menu_item_new_with_label(_("The list is empty"));
        gtk_widget_set_sensitive(mi, FALSE);
        gtk_menu_shell_append(GTK_MENU_SHELL(menu), mi);
    }
    g_ptr_array_free(order, TRUE);
    g_hash_table_destroy(subs);
    return menu;
}

static void
on_show_toggled(GtkCheckMenuItem *mi, gpointer data)
{
    if (gtk_check_menu_item_get_active(mi))
        bat_present(NULL);
    else
        bat_window_hide();
}

static void
append_action(GtkWidget *menu, const char *name)
{
    gtk_menu_shell_append(GTK_MENU_SHELL(menu), gtk_action_create_menu_item(bat_action(name)));
}

static GtkWidget *
build_menu(void)
{
    GtkWidget *menu = gtk_menu_new(), *mi;
    char      *m;

    /* arriba, lo que suena (no se elige) */
    m = g_markup_printf_escaped("<b>%s</b>", T.station ? T.station : BAT_NAME);
    mi = gtk_menu_item_new_with_label("");
    gtk_label_set_markup(GTK_LABEL(gtk_bin_get_child(GTK_BIN(mi))), m);
    gtk_widget_set_sensitive(mi, FALSE);
    gtk_menu_shell_append(GTK_MENU_SHELL(menu), mi);
    g_free(m);
    if (T.title) {
        GtkWidget *l;
        mi = gtk_menu_item_new_with_label(T.title);
        l = gtk_bin_get_child(GTK_BIN(mi));
        gtk_label_set_ellipsize(GTK_LABEL(l), PANGO_ELLIPSIZE_END);
        gtk_label_set_max_width_chars(GTK_LABEL(l), 40);
        gtk_widget_set_sensitive(mi, FALSE);
        gtk_menu_shell_append(GTK_MENU_SHELL(menu), mi);
    }
    gtk_menu_shell_append(GTK_MENU_SHELL(menu), gtk_separator_menu_item_new());

    append_action(menu, "PlayStop");
    append_action(menu, "Prev");
    append_action(menu, "Next");
    append_action(menu, "Mute");
    append_action(menu, "Record");
    gtk_menu_shell_append(GTK_MENU_SHELL(menu), gtk_separator_menu_item_new());

    mi = gtk_menu_item_new_with_mnemonic(_("_Stations"));
    gtk_menu_item_set_submenu(GTK_MENU_ITEM(mi), stations_menu());
    gtk_menu_shell_append(GTK_MENU_SHELL(menu), mi);
    append_action(menu, "Browse");
    gtk_menu_shell_append(GTK_MENU_SHELL(menu), gtk_separator_menu_item_new());

    mi = gtk_check_menu_item_new_with_mnemonic(_("Show _BatRadio"));
    gtk_check_menu_item_set_active(GTK_CHECK_MENU_ITEM(mi), bat_window_shown());
    g_signal_connect(mi, "toggled", G_CALLBACK(on_show_toggled), NULL);
    gtk_menu_shell_append(GTK_MENU_SHELL(menu), mi);
    append_action(menu, "Quit");

    gtk_widget_show_all(menu);
    return menu;
}

static void
on_popup(GtkStatusIcon *icon, guint button, guint time, gpointer data)
{
    if (T.menu)
        gtk_widget_destroy(T.menu);
    T.menu = build_menu();
    gtk_menu_popup(GTK_MENU(T.menu), NULL, NULL, gtk_status_icon_position_menu, icon,
                   button, time);
}

/* ---- clics y rueda --------------------------------------------------- */

static void
on_activate(GtkStatusIcon *icon, gpointer data)
{
    if (bat_window_shown())
        bat_window_hide();
    else
        bat_present(NULL);
}

static gboolean
on_press(GtkStatusIcon *icon, GdkEventButton *ev, gpointer data)
{
    if (ev->type == GDK_BUTTON_PRESS && ev->button == 2) {
        gtk_action_activate(bat_action("PlayStop"));
        return TRUE;
    }
    return FALSE;
}

static gboolean
on_scroll(GtkStatusIcon *icon, GdkEventScroll *ev, gpointer data)
{
    if (ev->direction == GDK_SCROLL_UP || ev->direction == GDK_SCROLL_RIGHT)
        bat_volume_step(+0.05);
    else
        bat_volume_step(-0.05);
    return TRUE;
}

/* Si la bandeja desaparece (se cerró o se reinició el panel) con la
 * ventana escondida, la ventana vuelve: si no, BatRadio quedaría invisible. */
static void
on_embedded(GObject *o, GParamSpec *ps, gpointer data)
{
    if (!gtk_status_icon_is_embedded(T.icon) && !bat_window_shown())
        bat_present(NULL);
}

/* ---- prender y apagar ------------------------------------------------ */

void
tray_init(void)
{
    if (T.icon)
        return;
    T.icon = gtk_status_icon_new_from_icon_name(BAT_APP);
    gtk_status_icon_set_title(T.icon, BAT_NAME);
    gtk_status_icon_set_name(T.icon, BAT_APP);
    gtk_status_icon_set_visible(T.icon, FALSE);
    g_signal_connect(T.icon, "size-changed", G_CALLBACK(on_size_changed), NULL);
    g_signal_connect(T.icon, "activate", G_CALLBACK(on_activate), NULL);
    g_signal_connect(T.icon, "popup-menu", G_CALLBACK(on_popup), NULL);
    g_signal_connect(T.icon, "button-press-event", G_CALLBACK(on_press), NULL);
    g_signal_connect(T.icon, "scroll-event", G_CALLBACK(on_scroll), NULL);
    g_signal_connect(T.icon, "notify::embedded", G_CALLBACK(on_embedded), NULL);
    set_tooltip(NULL);
}

void
tray_set_visible(gboolean on)
{
    if (!T.icon)
        return;
    gtk_status_icon_set_visible(T.icon, on);
    if (!on && !bat_window_shown())   /* sin ícono, la ventana tiene que verse */
        bat_present(NULL);
}

gboolean
tray_embedded(void)
{
    return T.icon && gtk_status_icon_get_visible(T.icon) &&
           gtk_status_icon_is_embedded(T.icon);
}
