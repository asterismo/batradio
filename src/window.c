/* window.c - la ventana, en dos disposiciones
 *
 * Copyright (C) 2026 Santiago Roland Alvarez (@asterismo)
 * Licencia: GNU GPL v3 o posterior. Ver COPYING.
 *
 * Horizontal (la de siempre de BatRadio): a la izquierda el equipo de
 * audio (la radio que suena con su ícono, el tema, las barritas, grabar,
 * el volumen y el ecualizador) y a la derecha la lista de radios.
 * Vertical (como Goodvibes): arriba lo que suena, las barritas y, si se
 * quiere, el ecualizador; abajo la lista. Se cambia en el menú Ver; las
 * partes son las mismas y se mudan de una a otra. El menú, la barra de
 * herramientas normal o compacta (Ctrl+Alt+H) y F1 son los de toda la
 * familia.
 */
#include <string.h>
#include <gdk/gdkx.h>
#include "batradio.h"
#include "tbstyle.h"

typedef struct {
    GtkWidget           *win, *menubar, *toolbar, *list;
    GtkWidget           *logo, *name_label, *title_label, *detail_label;
    GtkWidget           *infobar, *info_label;
    GtkWidget           *state_label, *format_label, *volume_label;
    GtkWidget           *volume_scale;
    GtkWidget           *body;                 /* lo de entre la barra y el estado */
    GtkWidget           *header, *volbox, *spectrum, *eqpanel, *recbox, *listbox;
    GtkWidget           *rec_label, *paned, *vbox;
    guint                rec_timer;
    GtkTreeModel        *filter;       /* la lista filtrada por estilo o búsqueda */
    GtkWidget           *style_combo, *search;
    GPtrArray           *style_keys;   /* el estilo de cada renglón del combo ("" = todos) */
    char                *style;        /* el estilo elegido, o NULL: todos */
    guint                list_idle;
    GtkActionGroup      *ag;
    GtkUIManager        *ui;
    GtkListStore        *store;
    GtkTreeRowReference *current;   /* la radio que tiene el reproductor */
    Player              *player;
    gboolean             syncing;
} BatWin;

static BatWin W;

/* La radio que se escucha desde el buscador sin agregarla a la lista */
static struct {
    char      *uri, *name, *genre, *homepage;
    GdkPixbuf *logo;
} P;

static void
preview_clear(void)
{
    g_clear_pointer(&P.uri, g_free);
    g_clear_pointer(&P.name, g_free);
    g_clear_pointer(&P.genre, g_free);
    g_clear_pointer(&P.homepage, g_free);
    g_clear_object(&P.logo);
}

/* se está escuchando una radio que no está en la lista */
static gboolean
previewing(void)
{
    return P.uri && g_strcmp0(P.uri, player_location(W.player)) == 0;
}

static GtkAction *
act(const char *name)
{
    return gtk_action_group_get_action(W.ag, name);
}

static void
open_link(const char *uri)
{
    GError *err = NULL;

    if (!gtk_show_uri(gtk_widget_get_screen(W.win), uri, GDK_CURRENT_TIME, &err)) {
        char *argv[] = { "xdg-open", (char *)uri, NULL };
        g_clear_error(&err);
        g_spawn_async(NULL, argv, NULL, G_SPAWN_SEARCH_PATH, NULL, NULL, NULL, NULL);
    }
}

static gboolean
on_activate_link(GtkLabel *l, const char *uri, gpointer data)
{
    open_link(uri);
    return TRUE;
}

/* ---- la radio actual ------------------------------------------------- */

static gboolean
current_iter(GtkTreeIter *it)
{
    GtkTreePath *path;
    gboolean     ok;

    if (!W.current || !gtk_tree_row_reference_valid(W.current))
        return FALSE;
    path = gtk_tree_row_reference_get_path(W.current);
    ok = gtk_tree_model_get_iter(GTK_TREE_MODEL(W.store), it, path);
    gtk_tree_path_free(path);
    return ok;
}

static void
set_current(GtkTreeIter *it)
{
    GtkTreeIter  old;
    GtkTreePath *path;

    if (current_iter(&old))
        gtk_list_store_set(W.store, &old, ST_ICON, NULL, -1);
    if (W.current)
        gtk_tree_row_reference_free(W.current);
    W.current = NULL;
    if (it) {
        path = gtk_tree_model_get_path(GTK_TREE_MODEL(W.store), it);
        W.current = gtk_tree_row_reference_new(GTK_TREE_MODEL(W.store), path);
        gtk_tree_path_free(path);
    }
}

/* que se vea la elegida (cuando la lista ya tiene tamaño) */
static gboolean
scroll_to_cursor(gpointer data)
{
    GtkTreePath *path = NULL;

    gtk_tree_view_get_cursor(GTK_TREE_VIEW(W.list), &path, NULL);
    if (path) {
        gtk_tree_view_scroll_to_cell(GTK_TREE_VIEW(W.list), path, NULL, TRUE, 0.5, 0);
        gtk_tree_path_free(path);
    }
    return FALSE;
}

/* La lista puede verse entera (el modelo es W.store) o filtrada (W.filter):
 * estas dos pasan de un renglón a otro. */
static gboolean
filtered(void)
{
    return gtk_tree_view_get_model(GTK_TREE_VIEW(W.list)) != GTK_TREE_MODEL(W.store);
}

static gboolean
to_view(GtkTreeIter *store_it, GtkTreeIter *view_it)
{
    if (!filtered()) {
        *view_it = *store_it;
        return TRUE;
    }
    return gtk_tree_model_filter_convert_child_iter_to_iter(GTK_TREE_MODEL_FILTER(W.filter),
                                                            view_it, store_it);
}

static void
to_store(GtkTreeIter *view_it, GtkTreeIter *store_it)
{
    if (!filtered())
        *store_it = *view_it;
    else
        gtk_tree_model_filter_convert_iter_to_child_iter(GTK_TREE_MODEL_FILTER(W.filter),
                                                         store_it, view_it);
}

static void
select_iter(GtkTreeIter *it)
{
    GtkTreeIter  v;
    GtkTreePath *path;

    if (!to_view(it, &v))
        return;   /* no se ve con el filtro de ahora */
    path = gtk_tree_model_get_path(gtk_tree_view_get_model(GTK_TREE_VIEW(W.list)), &v);
    gtk_tree_view_set_cursor(GTK_TREE_VIEW(W.list), path, NULL, FALSE);
    gtk_tree_path_free(path);
    g_idle_add_full(G_PRIORITY_LOW, scroll_to_cursor, NULL, NULL);
}

static gboolean
selected_iter(GtkTreeIter *it)
{
    GtkTreeIter v;

    if (!gtk_tree_selection_get_selected(gtk_tree_view_get_selection(GTK_TREE_VIEW(W.list)), NULL, &v))
        return FALSE;
    to_store(&v, it);
    return TRUE;
}

static void stop_recording(void);

static void
want_logo(GtkTreeIter *it, gboolean force)
{
    char *uri, *logo, *home;

    gtk_tree_model_get(GTK_TREE_MODEL(W.store), it, ST_URI, &uri, ST_LOGO_URL, &logo,
                       ST_HOMEPAGE, &home, -1);
    logos_want(uri, logo, home, force);
    g_free(uri);
    g_free(logo);
    g_free(home);
}

static void
play_iter(GtkTreeIter *it)
{
    char *uri;

    gtk_tree_model_get(GTK_TREE_MODEL(W.store), it, ST_URI, &uri, -1);
    if (record_active() && g_strcmp0(uri, player_location(W.player)) != 0)
        stop_recording();   /* lo que se grababa era de la otra radio */
    preview_clear();
    set_current(it);
    want_logo(it, FALSE);
    select_iter(it);
    player_open(W.player, uri);
    player_play(W.player);
    g_free(prefs.last_uri);
    prefs.last_uri = uri;
}

/* ---- mostrar lo que pasa ------------------------------------------- */

static void
show_info(GtkMessageType type, const char *text)
{
    if (!text) {
        gtk_widget_hide(W.infobar);
        return;
    }
    gtk_info_bar_set_message_type(GTK_INFO_BAR(W.infobar), type);
    gtk_label_set_text(GTK_LABEL(W.info_label), text);
    gtk_widget_show(W.infobar);
}

/* el ícono de arriba: el de la radio, si tiene, o el de BatRadio */
static void
set_logo(void)
{
    GtkIconTheme *t = gtk_icon_theme_get_default();
    const char   *names[] = { BAT_APP, "audio-x-generic", NULL };
    int           i, px = prefs.layout == LAYOUT_HORIZONTAL ? 64 : 48;
    GtkTreeIter   it;

    if (current_iter(&it)) {
        char      *uri;
        GdkPixbuf *pb;
        gtk_tree_model_get(GTK_TREE_MODEL(W.store), &it, ST_URI, &uri, -1);
        pb = logos_get(uri, px);
        g_free(uri);
        if (pb) {
            gtk_image_set_from_pixbuf(GTK_IMAGE(W.logo), pb);
            g_object_unref(pb);
            return;
        }
    } else if (previewing() && P.logo) {
        int        w = gdk_pixbuf_get_width(P.logo), h = gdk_pixbuf_get_height(P.logo);
        double     s = (double)px / MAX(w, h);
        GdkPixbuf *pb = gdk_pixbuf_scale_simple(P.logo, MAX(1, w * s), MAX(1, h * s),
                                                GDK_INTERP_BILINEAR);
        gtk_image_set_from_pixbuf(GTK_IMAGE(W.logo), pb);
        g_object_unref(pb);
        return;
    }
    for (i = 0; names[i]; i++)
        if (gtk_icon_theme_has_icon(t, names[i])) {
            gtk_image_set_from_icon_name(GTK_IMAGE(W.logo), names[i], GTK_ICON_SIZE_DIALOG);
            gtk_image_set_pixel_size(GTK_IMAGE(W.logo), px);
            return;
        }
    gtk_image_set_from_stock(GTK_IMAGE(W.logo), GTK_STOCK_NETWORK, GTK_ICON_SIZE_DIALOG);
}

static void
update_volume_label(void)
{
    char *s;

    if (prefs.mute)
        s = g_strdup(_("Muted"));
    else
        s = g_strdup_printf(_("Volume %d %%"), (int)(prefs.volume * 100 + .5));
    gtk_label_set_text(GTK_LABEL(W.volume_label), s);
    g_free(s);
}

static void
update_all(void)
{
    static PlayerState last_state = PS_STOPPED;
    Player     *p = W.player;
    PlayerState st = player_state(p);
    GtkTreeIter it;
    gboolean    have = current_iter(&it);
    char       *name = NULL, *genre = NULL, *line, *esc, *t;
    const char *icon = NULL, *state;
    GString    *detail;

    /* el ícono en la lista; el nombre que da la radio, si no tenía */
    if (have) {
        gboolean autoname;
        switch (st) {
        case PS_PLAYING:  icon = GTK_STOCK_MEDIA_PLAY; break;
        case PS_RESOLVING:
        case PS_CONNECTING:
        case PS_BUFFERING:
        case PS_WAITING:  icon = GTK_STOCK_REFRESH; break;
        case PS_FAILED:   icon = GTK_STOCK_DIALOG_WARNING; break;
        default:          icon = NULL; break;
        }
        gtk_list_store_set(W.store, &it, ST_ICON, icon, -1);
        gtk_tree_model_get(GTK_TREE_MODEL(W.store), &it, ST_NAME, &name, ST_GENRE, &genre,
                           ST_AUTO, &autoname, -1);
        if (autoname && player_station(p)) {
            g_free(name);
            name = g_strdup(player_station(p));
            gtk_list_store_set(W.store, &it, ST_NAME, name, ST_AUTO, FALSE, -1);
            if (!*genre && player_genre(p))
                gtk_list_store_set(W.store, &it, ST_GENRE, player_genre(p), -1);
            stations_save(W.store);
        }
        /* la página que manda la radio (icy-url): de ahí sale el ícono */
        if (player_homepage(p) && uri_is_remote(player_homepage(p))) {
            char *home;
            gtk_tree_model_get(GTK_TREE_MODEL(W.store), &it, ST_HOMEPAGE, &home, -1);
            if (!home || !*home) {
                gtk_list_store_set(W.store, &it, ST_HOMEPAGE, player_homepage(p), -1);
                stations_save(W.store);
                want_logo(&it, FALSE);
            }
            g_free(home);
        }
    }

    if (!have && previewing()) {
        name = g_strdup(P.name);
        genre = g_strdup(P.genre);
    }

    /* arriba: la radio y el tema */
    esc = g_markup_escape_text(name ? name : BAT_NAME, -1);
    line = g_strdup_printf("<span size='large' weight='bold'>%s</span>", esc);
    gtk_label_set_markup(GTK_LABEL(W.name_label), line);
    g_free(line);
    g_free(esc);

    switch (st) {
    case PS_PLAYING:
        if (player_title(p)) {
            esc = g_markup_escape_text(player_title(p), -1);
            line = g_strdup_printf("<span size='large'>%s</span>", esc);
            g_free(esc);
        } else {
            line = g_markup_printf_escaped("<i>%s</i>", _("The station does not say what is playing."));
        }
        break;
    case PS_RESOLVING:
    case PS_CONNECTING:
        line = g_markup_escape_text(_("Connecting…"), -1);
        break;
    case PS_BUFFERING:
        t = g_strdup_printf(_("Loading… %d %%"), player_buffer(p));
        line = g_markup_escape_text(t, -1);
        g_free(t);
        break;
    case PS_WAITING:
        t = g_strdup_printf(_("It was cut off. Connecting again in %d s (attempt %d)…"),
                            player_retry_in(p), player_attempt(p));
        line = g_markup_escape_text(t, -1);
        g_free(t);
        break;
    case PS_FAILED:
        line = g_markup_escape_text(_("This station could not be played."), -1);
        break;
    default:
        line = g_markup_printf_escaped("<i>%s</i>", have ? _("Stopped. Press Space to listen.")
                                       : _("Choose a station: double click or Enter."));
        break;
    }
    gtk_label_set_markup(GTK_LABEL(W.title_label), line);
    gtk_widget_set_tooltip_text(W.title_label, st == PS_PLAYING ? player_title(p) : NULL);
    g_free(line);

    detail = g_string_new(NULL);
    t = g_strdup(player_genre(p) ? player_genre(p) : genre);
    if (t && *t) {
        esc = g_markup_escape_text(t, -1);
        g_string_append(detail, esc);
        g_free(esc);
    }
    g_free(t);
    if (player_homepage(p) && uri_is_remote(player_homepage(p))) {
        char *host = uri_host(player_homepage(p));
        char *a = g_markup_printf_escaped("<a href=\"%s\">%s</a>", player_homepage(p), host);
        if (detail->len)
            g_string_append(detail, "  ·  ");
        g_string_append(detail, a);
        g_free(a);
        g_free(host);
    }
    if (!have && previewing()) {
        const char *home = player_homepage(p) ? NULL : P.homepage;
        if (home && uri_is_remote(home)) {
            char *host = uri_host(home);
            char *a = g_markup_printf_escaped("<a href=\"%s\">%s</a>", home, host);
            if (detail->len)
                g_string_append(detail, "  ·  ");
            g_string_append(detail, a);
            g_free(a);
            g_free(host);
        }
        esc = g_markup_printf_escaped("%s<i>%s</i>", detail->len ? "  ·  " : "",
                                      _("not in your list"));
        g_string_append(detail, esc);
        g_free(esc);
    }
    line = g_strdup_printf("<small>%s</small>", detail->str);
    gtk_label_set_markup(GTK_LABEL(W.detail_label), line);
    g_free(line);
    g_string_free(detail, TRUE);

    /* la barra de estado */
    switch (st) {
    case PS_PLAYING:   state = _("Playing"); break;
    case PS_RESOLVING:
    case PS_CONNECTING: state = _("Connecting"); break;
    case PS_BUFFERING: state = _("Loading"); break;
    case PS_WAITING:   state = _("Reconnecting"); break;
    case PS_FAILED:    state = _("Failed"); break;
    default:           state = _("Stopped"); break;
    }
    if (record_active()) {
        char *s2 = g_strdup_printf(_("%s · recording"), state);
        gtk_label_set_text(GTK_LABEL(W.state_label), s2);
        g_free(s2);
    } else {
        gtk_label_set_text(GTK_LABEL(W.state_label), state);
    }
    {
        GString *f = g_string_new(NULL);
        if (st == PS_PLAYING || st == PS_BUFFERING) {
            if (player_codec(p))
                g_string_append(f, player_codec(p));
            if (player_bitrate(p))
                g_string_append_printf(f, "%s%u kbps", f->len ? " · " : "", player_bitrate(p) / 1000);
        }
        gtk_label_set_text(GTK_LABEL(W.format_label), f->str);
        g_string_free(f, TRUE);
    }

    /* Reproducir o Parar */
    {
        gboolean on = player_active(p);
        g_object_set(act("PlayStop"),
                     "stock-id", on ? GTK_STOCK_MEDIA_STOP : GTK_STOCK_MEDIA_PLAY,
                     "label", on ? _("_Stop") : _("_Play"),
                     "short-label", on ? _("Stop") : _("Play"),
                     "tooltip", on ? _("Stop the radio (Space)") : _("Listen to the chosen station (Space)"),
                     NULL);
        gtk_action_set_sensitive(act("CopyTitle"), player_title(p) != NULL && st == PS_PLAYING);
        gtk_action_set_sensitive(act("Reconnect"), have || previewing());
    }

    /* los avisos */
    if (st == PS_FAILED) {
        const char *why = player_missing(p) ? player_missing(p) : player_error(p);
        char *msg = g_strdup_printf("%s\n%s", why ? why : _("This station could not be played."),
                                    _("F5 tries again."));
        show_info(player_missing(p) ? GTK_MESSAGE_WARNING : GTK_MESSAGE_ERROR, msg);
        g_free(msg);
    } else if (st == PS_WAITING && player_error(p)) {
        show_info(GTK_MESSAGE_INFO, player_error(p));
    } else if (st == PS_PLAYING && last_state != PS_PLAYING) {
        show_info(GTK_MESSAGE_INFO, NULL);   /* volvió a sonar: el aviso de antes ya no va */
    }
    last_state = st;

    /* el título de la ventana */
    set_logo();
    if (name) {
        t = g_strdup_printf("%s%s — %s", record_active() ? "● " : "", name, BAT_NAME);
        gtk_window_set_title(GTK_WINDOW(W.win), t);
        g_free(t);
    } else {
        gtk_window_set_title(GTK_WINDOW(W.win), BAT_NAME);
    }
    tray_update(name, st == PS_PLAYING ? player_title(p) : NULL, state,
                player_active(p), record_active());
    g_free(name);
    g_free(genre);
}

static void
on_player(Player *p, gpointer data)
{
    update_all();
}

/* ---- agregar radios ---------------------------------------------- */

/* Agrega una dirección (si no estaba) y la elige. name NULL: el nombre
 * provisorio es el host, y se cambia por el que dé la radio. */
static void
add_station_full(const char *uri, const char *name, const char *genre, const char *logo,
                 const char *homepage, gboolean play)
{
    GtkTreeIter it;

    if (!stations_find(W.store, uri, &it)) {
        char *host = NULL;
        if (!name || !*name)
            host = uri_host(uri);
        stations_append(W.store, &it, host ? host : name, genre, uri, host != NULL);
        gtk_list_store_set(W.store, &it, ST_LOGO_URL, logo, ST_HOMEPAGE, homepage, -1);
        g_free(host);
        stations_save(W.store);
        want_logo(&it, FALSE);
    }
    if (play) {
        play_iter(&it);
    } else {
        select_iter(&it);
    }
}

static void
add_station(const char *uri, const char *name, const char *genre, gboolean play)
{
    add_station_full(uri, name, genre, NULL, NULL, play);
}

/* Una lista con varias radios distintas (no los servidores de repuesto
 * de una sola): se agregan todas. */
static gboolean
many_stations(Playlist *pl)
{
    GHashTable *seen;
    guint       i, n;

    if (pl->entries->len < 2)
        return FALSE;
    seen = g_hash_table_new(g_str_hash, g_str_equal);
    for (i = 0; i < pl->entries->len; i++) {
        PlEntry *e = g_ptr_array_index(pl->entries, i);
        if (e->title)
            g_hash_table_add(seen, e->title);
    }
    n = g_hash_table_size(seen);
    g_hash_table_destroy(seen);
    return n > 1;
}

void
bat_open(const char *location, gboolean play)
{
    char     *loc = g_strstrip(g_strdup(location));
    char     *path = NULL;
    Playlist *pl;

    if (!*loc) {
        g_free(loc);
        return;
    }
    if (g_str_has_prefix(loc, "file://"))
        path = g_filename_from_uri(loc, NULL, NULL);
    else if (!uri_is_remote(loc) && g_file_test(loc, G_FILE_TEST_EXISTS)) {
        if (g_path_is_absolute(loc)) {
            path = g_strdup(loc);
        } else {
            char *cwd = g_get_current_dir();
            path = g_build_filename(cwd, loc, NULL);
            g_free(cwd);
        }
    }

    if (!path) {                     /* una dirección de internet */
        if (!strstr(loc, "://")) {
            char *t = g_strconcat("http://", loc, NULL);
            g_free(loc);
            loc = t;
        }
        add_station(loc, NULL, NULL, play);
        g_free(loc);
        return;
    }

    pl = playlist_load_file(path, NULL);
    if (pl && !pl->hls && many_stations(pl)) {
        GtkTreeIter it;
        guint       i, added = 0;
        GtkTreeIter first;
        gboolean    have_first = FALSE;
        for (i = 0; i < pl->entries->len; i++) {
            PlEntry *e = g_ptr_array_index(pl->entries, i);
            if (!stations_find(W.store, e->uri, &it)) {
                stations_append_entry(W.store, &it, e);
                want_logo(&it, FALSE);
                added++;
            }
            if (!have_first) {
                first = it;
                have_first = TRUE;
            }
        }
        if (added)
            stations_save(W.store);
        if (have_first) {
            if (play)
                play_iter(&first);
            else
                select_iter(&first);
        }
        {
            char *msg = g_strdup_printf(ngettext("%u station added to the list.",
                                                 "%u stations added to the list.", added), added);
            show_info(GTK_MESSAGE_INFO, msg);
            g_free(msg);
        }
    } else if (pl && !pl->hls && pl->entries->len) {
        PlEntry *e = g_ptr_array_index(pl->entries, 0);
        char    *base = g_path_get_basename(path), *dot = strrchr(base, '.');
        if (dot && dot != base)
            *dot = '\0';
        add_station_full(e->uri, e->title ? e->title : pl->title ? pl->title : base, e->genre,
                         e->logo, e->homepage, play);
        g_free(base);
    } else {
        /* un archivo de sonido, un .m3u8 de HLS, o algo que GStreamer sabrá */
        char *uri = g_filename_to_uri(path, NULL, NULL);
        char *base = g_path_get_basename(path);
        add_station(uri, base, NULL, play);
        g_free(base);
        g_free(uri);
    }
    playlist_free(pl);
    g_free(path);
    g_free(loc);
}

/* ---- lo que usan la bandeja y la segunda instancia ------------------ */

static void set_volume(double v);

static struct {
    int      x, y;
    gboolean have;            /* dónde estaba la ventana al esconderla */
    gboolean start_hidden;    /* batradio --tray */
} H;

GtkAction *
bat_action(const char *name)
{
    return act(name);
}

GtkTreeModel *
bat_stations(void)
{
    return GTK_TREE_MODEL(W.store);
}

/* la que suena o la elegida para sonar (también la del buscador) */
const char *
bat_current_uri(void)
{
    return player_location(W.player);
}

void
bat_play_uri(const char *uri)
{
    GtkTreeIter it;

    if (stations_find(W.store, uri, &it)) {
        select_iter(&it);
        play_iter(&it);
    }
}

void
bat_volume_step(double delta)
{
    set_volume(prefs.volume + delta);
}

gboolean
bat_window_shown(void)
{
    return gtk_widget_get_visible(W.win) &&
           !(gdk_window_get_state(gtk_widget_get_window(W.win)) & GDK_WINDOW_STATE_ICONIFIED);
}

void
bat_window_hide(void)
{
    if (!gtk_widget_get_visible(W.win))
        return;
    gtk_window_get_position(GTK_WINDOW(W.win), &H.x, &H.y);
    H.have = TRUE;
    if (W.paned)
        prefs.paned = gtk_paned_get_position(GTK_PANED(W.paned));
    prefs_save();
    gtk_widget_hide(W.win);
}

/* Mostrar la ventana y traerla al frente: desde la bandeja, o porque se
 * abrió BatRadio otra vez. Con el id de arranque del lanzador (si lo hay),
 * el gestor de ventanas sabe que lo pidió el usuario y no la deja atrás. */
void
bat_present(const char *startup_id)
{
    if (!gtk_widget_get_visible(W.win)) {
        if (H.have)
            gtk_window_move(GTK_WINDOW(W.win), H.x, H.y);
        gtk_widget_show(W.win);
    }
    gtk_window_deiconify(GTK_WINDOW(W.win));
    if (startup_id && *startup_id) {
        gtk_window_set_startup_id(GTK_WINDOW(W.win), startup_id);
        gdk_notify_startup_complete_with_id(startup_id);
    }
    gtk_window_present_with_time(GTK_WINDOW(W.win),
                                 gdk_x11_get_server_time(gtk_widget_get_window(W.win)));
}

void
bat_start_hidden(void)
{
    H.start_hidden = TRUE;
}

/* batradio --tray: si a los 3 segundos no apareció la bandeja, la ventana */
static gboolean
show_if_no_tray(gpointer data)
{
    if (!tray_embedded())
        bat_present(NULL);
    return FALSE;
}

static void
a_show_tray(GtkToggleAction *a, gpointer data)
{
    prefs.show_tray = gtk_toggle_action_get_active(a);
    tray_set_visible(prefs.show_tray);
    gtk_action_set_sensitive(act("CloseToTray"), prefs.show_tray);
    prefs_save();
}

static void
a_close_to_tray(GtkToggleAction *a, gpointer data)
{
    prefs.close_to_tray = gtk_toggle_action_get_active(a);
    prefs_save();
}

/* ---- lo que usa el buscador de Radio Browser ----------------------- */

gboolean
bat_has(const char *uri)
{
    GtkTreeIter it;

    return uri && stations_find(W.store, uri, &it);
}

void
bat_listen(const char *uri, const char *name, const char *genre, const char *homepage,
           GdkPixbuf *logo)
{
    GtkTreeIter it;

    if (stations_find(W.store, uri, &it)) {   /* ya está: como cualquier otra */
        play_iter(&it);
        return;
    }
    if (record_active() && g_strcmp0(uri, player_location(W.player)) != 0)
        stop_recording();
    preview_clear();
    P.uri = g_strdup(uri);
    P.name = g_strdup(name);
    P.genre = g_strdup(genre);
    P.homepage = g_strdup(homepage);
    P.logo = logo ? g_object_ref(logo) : NULL;
    set_current(NULL);
    gtk_tree_selection_unselect_all(gtk_tree_view_get_selection(GTK_TREE_VIEW(W.list)));
    player_open(W.player, uri);
    player_play(W.player);
    update_all();
}

/* Agrega una radio del buscador. FALSE si ya estaba. Si es la que se está
 * escuchando, pasa a ser la de la lista. */
gboolean
bat_add(const char *uri, const char *name, const char *genre, const char *logo_url,
        const char *homepage, GdkPixbuf *logo)
{
    GtkTreeIter it;
    gboolean    was_preview = previewing() && g_str_equal(P.uri, uri);

    if (!uri || stations_find(W.store, uri, &it))
        return FALSE;
    if (logo)
        logos_put(uri, logo);
    add_station_full(uri, name, genre, logo_url, homepage, FALSE);
    if (was_preview && stations_find(W.store, uri, &it)) {
        preview_clear();
        set_current(&it);
        g_free(prefs.last_uri);
        prefs.last_uri = g_strdup(uri);
        update_all();
    }
    return TRUE;
}

/* El estilo para una radio nueva: uno de la lista que coincida con alguna
 * de sus etiquetas («jazz» → «Jazz»); si no, la primera etiqueta con
 * mayúscula; si no tiene, el país. */
char *
bat_style_for(const char *tags, const char *country)
{
    GHashTable *styles = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_free);
    GtkTreeIter it;
    gboolean    valid = gtk_tree_model_get_iter_first(GTK_TREE_MODEL(W.store), &it);
    char      **v = g_strsplit(tags ? tags : "", ",", -1), *res = NULL;
    int         i;

    while (valid) {
        char *g;
        gtk_tree_model_get(GTK_TREE_MODEL(W.store), &it, ST_GENRE, &g, -1);
        if (g && *g)
            g_hash_table_insert(styles, g_utf8_casefold(g, -1), g);
        else
            g_free(g);
        valid = gtk_tree_model_iter_next(GTK_TREE_MODEL(W.store), &it);
    }
    for (i = 0; v[i] && !res; i++) {
        char       *k = g_utf8_casefold(g_strstrip(v[i]), -1);
        const char *s = g_hash_table_lookup(styles, k);
        if (s)
            res = g_strdup(s);
        g_free(k);
    }
    if (!res && v[0] && *v[0]) {
        gunichar c = g_utf8_get_char(v[0]);
        char     up[8] = "";
        g_unichar_to_utf8(g_unichar_totitle(c), up);
        res = g_strconcat(up, g_utf8_next_char(v[0]), NULL);
    }
    if (!res)
        res = g_strdup(country && *country ? country : "");
    g_strfreev(v);
    g_hash_table_destroy(styles);
    return res;
}

static void
a_browse(GtkAction *a, gpointer data)
{
    browser_show(GTK_WINDOW(W.win));
}

/* ---- acciones ---------------------------------------------------- */

static void
a_play_stop(GtkAction *a, gpointer data)
{
    GtkTreeIter sel, cur;
    gboolean    have_sel = selected_iter(&sel), have_cur = current_iter(&cur);

    if (player_active(W.player)) {
        player_stop(W.player);
        return;
    }
    if (have_sel && have_cur) {
        GtkTreePath *a1 = gtk_tree_model_get_path(GTK_TREE_MODEL(W.store), &sel);
        GtkTreePath *a2 = gtk_tree_model_get_path(GTK_TREE_MODEL(W.store), &cur);
        gboolean     same = gtk_tree_path_compare(a1, a2) == 0;
        gtk_tree_path_free(a1);
        gtk_tree_path_free(a2);
        if (same) {
            player_play(W.player);
            return;
        }
    }
    if (have_sel)
        play_iter(&sel);
    else if (have_cur)
        player_play(W.player);
    else if (gtk_tree_model_get_iter_first(GTK_TREE_MODEL(W.store), &sel))
        play_iter(&sel);
}

/* la anterior o la siguiente de las que se ven */
static void
step(int dir)
{
    GtkTreeModel *m = gtk_tree_view_get_model(GTK_TREE_VIEW(W.list));
    GtkTreeIter   it, v;
    GtkTreePath  *path;
    int           n = gtk_tree_model_iter_n_children(m, NULL), i;

    if (!n)
        return;
    if ((current_iter(&it) && to_view(&it, &v)) || gtk_tree_selection_get_selected(
            gtk_tree_view_get_selection(GTK_TREE_VIEW(W.list)), NULL, &v)) {
        path = gtk_tree_model_get_path(m, &v);
        i = (gtk_tree_path_get_indices(path)[0] + dir + n) % n;
        gtk_tree_path_free(path);
    } else {
        i = dir > 0 ? 0 : n - 1;
    }
    if (gtk_tree_model_iter_nth_child(m, &v, NULL, i)) {
        to_store(&v, &it);
        play_iter(&it);
    }
}

static void a_prev(GtkAction *a, gpointer d) { step(-1); }
static void a_next(GtkAction *a, gpointer d) { step(+1); }

static void
a_reconnect(GtkAction *a, gpointer data)
{
    GtkTreeIter it;

    if (current_iter(&it))
        play_iter(&it);
    else if (previewing()) {
        player_open(W.player, P.uri);
        player_play(W.player);
    }
}

static void
set_volume(double v)
{
    gtk_range_set_value(GTK_RANGE(W.volume_scale), CLAMP(v, 0, 1) * 100);
}

static void a_vol_up(GtkAction *a, gpointer d)   { set_volume(prefs.volume + .05); }
static void a_vol_down(GtkAction *a, gpointer d) { set_volume(prefs.volume - .05); }

static void
on_volume(GtkRange *r, gpointer data)
{
    prefs.volume = gtk_range_get_value(r) / 100;
    player_set_volume(W.player, prefs.volume);
    update_volume_label();
}

static void
a_mute(GtkToggleAction *a, gpointer data)
{
    prefs.mute = gtk_toggle_action_get_active(a);
    player_set_mute(W.player, prefs.mute);
    g_object_set(a, "icon-name", prefs.mute ? "audio-volume-muted" : "audio-volume-high", NULL);
    update_volume_label();
}

static void
copy_text(const char *s)
{
    gtk_clipboard_set_text(gtk_clipboard_get(GDK_SELECTION_CLIPBOARD), s, -1);
    gtk_clipboard_set_text(gtk_clipboard_get(GDK_SELECTION_PRIMARY), s, -1);
}

static void
a_copy_title(GtkAction *a, gpointer data)
{
    if (player_title(W.player))
        copy_text(player_title(W.player));
}

static void
a_copy_uri(GtkAction *a, gpointer data)
{
    GtkTreeIter it;
    char       *uri;

    if (!selected_iter(&it) && !current_iter(&it))
        return;
    gtk_tree_model_get(GTK_TREE_MODEL(W.store), &it, ST_URI, &uri, -1);
    copy_text(uri);
    g_free(uri);
}

static void
a_remove(GtkAction *a, gpointer data)
{
    GtkTreeIter it, cur;
    GtkWidget  *d;
    char       *name;
    int         r;

    if (!selected_iter(&it))
        return;
    gtk_tree_model_get(GTK_TREE_MODEL(W.store), &it, ST_NAME, &name, -1);
    d = gtk_message_dialog_new(GTK_WINDOW(W.win), GTK_DIALOG_MODAL, GTK_MESSAGE_QUESTION,
                               GTK_BUTTONS_NONE, _("Remove «%s» from the list?"), name);
    gtk_dialog_add_buttons(GTK_DIALOG(d), GTK_STOCK_CANCEL, GTK_RESPONSE_CANCEL,
                           GTK_STOCK_REMOVE, GTK_RESPONSE_OK, NULL);
    gtk_dialog_set_default_response(GTK_DIALOG(d), GTK_RESPONSE_OK);
    r = gtk_dialog_run(GTK_DIALOG(d));
    gtk_widget_destroy(d);
    g_free(name);
    if (r != GTK_RESPONSE_OK)
        return;
    if (current_iter(&cur)) {
        GtkTreePath *p1 = gtk_tree_model_get_path(GTK_TREE_MODEL(W.store), &it);
        GtkTreePath *p2 = gtk_tree_model_get_path(GTK_TREE_MODEL(W.store), &cur);
        if (gtk_tree_path_compare(p1, p2) == 0) {
            player_open(W.player, NULL);   /* se para y se olvida */
            set_current(NULL);
        }
        gtk_tree_path_free(p1);
        gtk_tree_path_free(p2);
    }
    if (gtk_list_store_remove(W.store, &it))
        select_iter(&it);
    stations_save(W.store);
    update_all();
}

/* Ctrl+L: la dirección (si hay una copiada, ya viene puesta), el nombre y el estilo */
static void
a_add_url(GtkAction *a, gpointer data)
{
    GtkWidget  *d, *table, *url, *name, *genre, *l;
    GHashTable *genres = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    GList      *keys, *k;
    GtkTreeIter it;
    gboolean    valid;
    char       *clip;
    int         row = 0;

    d = gtk_dialog_new_with_buttons(_("Add a Station"), GTK_WINDOW(W.win),
                                    GTK_DIALOG_MODAL | GTK_DIALOG_NO_SEPARATOR,
                                    GTK_STOCK_CANCEL, GTK_RESPONSE_CANCEL, NULL);
    l = gtk_dialog_add_button(GTK_DIALOG(d), _("_Add and Listen"), GTK_RESPONSE_OK);
    gtk_button_set_image(GTK_BUTTON(l), gtk_image_new_from_stock(GTK_STOCK_ADD, GTK_ICON_SIZE_BUTTON));
    gtk_dialog_set_default_response(GTK_DIALOG(d), GTK_RESPONSE_OK);

    table = gtk_table_new(4, 2, FALSE);
    gtk_container_set_border_width(GTK_CONTAINER(table), 10);
    gtk_table_set_row_spacings(GTK_TABLE(table), 6);
    gtk_table_set_col_spacings(GTK_TABLE(table), 8);

    url = gtk_entry_new();
    gtk_entry_set_activates_default(GTK_ENTRY(url), TRUE);
    gtk_entry_set_width_chars(GTK_ENTRY(url), 46);
    clip = gtk_clipboard_wait_for_text(gtk_clipboard_get(GDK_SELECTION_CLIPBOARD));
    if (clip && uri_is_remote(g_strstrip(clip)) && !strchr(clip, '\n'))
        gtk_entry_set_text(GTK_ENTRY(url), clip);
    g_free(clip);
    name = gtk_entry_new();
    gtk_entry_set_activates_default(GTK_ENTRY(name), TRUE);
    gtk_widget_set_tooltip_text(name, _("If you leave it empty, the station's own name is used"));
    genre = gtk_combo_box_entry_new_text();
    gtk_entry_set_activates_default(GTK_ENTRY(gtk_bin_get_child(GTK_BIN(genre))), TRUE);
    valid = gtk_tree_model_get_iter_first(GTK_TREE_MODEL(W.store), &it);
    while (valid) {
        char *g;
        gtk_tree_model_get(GTK_TREE_MODEL(W.store), &it, ST_GENRE, &g, -1);
        if (g && *g && !g_hash_table_contains(genres, g))
            g_hash_table_add(genres, g);
        else
            g_free(g);
        valid = gtk_tree_model_iter_next(GTK_TREE_MODEL(W.store), &it);
    }
    keys = g_list_sort(g_hash_table_get_keys(genres), (GCompareFunc)g_utf8_collate);
    for (k = keys; k; k = k->next)
        gtk_combo_box_append_text(GTK_COMBO_BOX(genre), k->data);
    g_list_free(keys);

#define ROW(text, w) \
    l = gtk_label_new_with_mnemonic(text); \
    gtk_misc_set_alignment(GTK_MISC(l), 0, .5); \
    gtk_label_set_mnemonic_widget(GTK_LABEL(l), w); \
    gtk_table_attach(GTK_TABLE(table), l, 0, 1, row, row + 1, GTK_FILL, 0, 0, 0); \
    gtk_table_attach(GTK_TABLE(table), w, 1, 2, row, row + 1, GTK_EXPAND | GTK_FILL, 0, 0, 0); \
    row++;
    ROW(_("_Address:"), url);
    ROW(_("_Name:"), name);
    ROW(_("_Style:"), genre);
#undef ROW
    l = gtk_label_new(_("The stream address (http://…) or a .pls, .m3u or .xspf from the station's page."));
    gtk_label_set_line_wrap(GTK_LABEL(l), TRUE);
    gtk_misc_set_alignment(GTK_MISC(l), 0, 0);
    gtk_widget_set_sensitive(l, FALSE);
    gtk_table_attach(GTK_TABLE(table), l, 1, 2, row, row + 1, GTK_FILL, 0, 0, 0);
    gtk_box_pack_start(GTK_BOX(gtk_dialog_get_content_area(GTK_DIALOG(d))), table, TRUE, TRUE, 0);
    gtk_widget_show_all(d);

    while (gtk_dialog_run(GTK_DIALOG(d)) == GTK_RESPONSE_OK) {
        char *u = g_strstrip(g_strdup(gtk_entry_get_text(GTK_ENTRY(url))));
        char *n = g_strstrip(g_strdup(gtk_entry_get_text(GTK_ENTRY(name))));
        char *g = g_strstrip(g_strdup(gtk_entry_get_text(GTK_ENTRY(gtk_bin_get_child(GTK_BIN(genre))))));
        if (!*u) {
            gtk_widget_grab_focus(url);
            g_free(u);
            g_free(n);
            g_free(g);
            continue;
        }
        if (!strstr(u, "://") && !g_file_test(u, G_FILE_TEST_EXISTS)) {
            char *t = g_strconcat("http://", u, NULL);
            g_free(u);
            u = t;
        }
        if (*n || *g) {
            if (strstr(u, "://") && !g_str_has_prefix(u, "file://"))
                add_station(u, *n ? n : NULL, g, TRUE);
            else
                bat_open(u, TRUE);
        } else {
            bat_open(u, TRUE);
        }
        g_free(u);
        g_free(n);
        g_free(g);
        break;
    }
    gtk_widget_destroy(d);
    g_hash_table_destroy(genres);
}

static void
add_list_filters(GtkWidget *d, gboolean save)
{
    static const struct { const char *name; const char *pat[3]; } kinds[] = {
        { N_("M3U list (.m3u): with icons, pages and styles"), { "*.[mM]3[uU]", "*.[mM]3[uU]8", NULL } },
        { N_("PLS list (.pls): only addresses and names"),     { "*.[pP][lL][sS]", NULL } },
        { N_("XSPF list (.xspf): with icons, pages and styles"), { "*.[xX][sS][pP][fF]", NULL } },
    };
    GtkFileFilter *f;
    int            i, k;

    if (!save) {
        f = gtk_file_filter_new();
        gtk_file_filter_set_name(f, _("Station lists (.m3u, .pls, .xspf)"));
        for (i = 0; i < 3; i++)
            for (k = 0; kinds[i].pat[k]; k++)
                gtk_file_filter_add_pattern(f, kinds[i].pat[k]);
        gtk_file_chooser_add_filter(GTK_FILE_CHOOSER(d), f);
    }
    for (i = 0; i < 3; i++) {
        f = gtk_file_filter_new();
        gtk_file_filter_set_name(f, _(kinds[i].name));
        for (k = 0; kinds[i].pat[k]; k++)
            gtk_file_filter_add_pattern(f, kinds[i].pat[k]);
        g_object_set_data(G_OBJECT(f), "kind", GINT_TO_POINTER(i == 0 ? PL_M3U : i == 1 ? PL_PLS : PL_XSPF));
        gtk_file_chooser_add_filter(GTK_FILE_CHOOSER(d), f);
    }
    if (!save) {
        f = gtk_file_filter_new();
        gtk_file_filter_set_name(f, _("All files"));
        gtk_file_filter_add_pattern(f, "*");
        gtk_file_chooser_add_filter(GTK_FILE_CHOOSER(d), f);
    }
}

/* ¿Agregar las radios a la lista o reemplazarla? */
enum { IMPORT_CANCEL, IMPORT_ADD, IMPORT_REPLACE };

static int
ask_add_or_replace(guint n)
{
    GtkWidget *d;
    int        r;

    if (!gtk_tree_model_iter_n_children(GTK_TREE_MODEL(W.store), NULL))
        return IMPORT_ADD;
    d = gtk_message_dialog_new(GTK_WINDOW(W.win), GTK_DIALOG_MODAL, GTK_MESSAGE_QUESTION,
                               GTK_BUTTONS_NONE,
                               ngettext("The file has %u station.", "The file has %u stations.", n), n);
    gtk_message_dialog_format_secondary_text(GTK_MESSAGE_DIALOG(d),
        _("Add them to your list (the ones already there are not repeated), or replace "
          "your list with them? If you replace it, the old one is kept in "
          "~/.config/batradio/radios.m3u.anterior."));
    gtk_dialog_add_buttons(GTK_DIALOG(d), GTK_STOCK_CANCEL, IMPORT_CANCEL,
                           _("_Replace My List"), IMPORT_REPLACE,
                           _("_Add to My List"), IMPORT_ADD, NULL);
    gtk_dialog_set_default_response(GTK_DIALOG(d), IMPORT_ADD);
    r = gtk_dialog_run(GTK_DIALOG(d));
    gtk_widget_destroy(d);
    return r < 0 ? IMPORT_CANCEL : r;
}

/* Importar las radios de varias listas: todas juntas, sin repetir */
static void
import_files(GSList *files)
{
    GPtrArray *entries = g_ptr_array_new();   /* PlEntry*, de las listas */
    GSList    *lists = NULL, *others = NULL, *l;
    guint      i, added = 0, already = 0;
    int        how;
    char      *cur = NULL, *msg;
    GtkTreeIter it, first;
    gboolean   have_first = FALSE;

    for (l = files; l; l = l->next) {
        Playlist *pl = playlist_load_file(l->data, NULL);   /* por la extensión o el contenido */
        if (pl && !pl->hls && pl->entries->len) {
            lists = g_slist_prepend(lists, pl);
            for (i = 0; i < pl->entries->len; i++)
                g_ptr_array_add(entries, pl->entries->pdata[i]);
        } else {
            playlist_free(pl);
            others = g_slist_append(others, l->data);   /* un archivo de sonido, un .m3u8 */
        }
    }
    /* una sola lista de una sola radio (con servidores de repuesto): como siempre */
    if (lists && !lists->next && !others) {
        Playlist *pl = lists->data;
        gboolean  many = FALSE;
        GHashTable *t = g_hash_table_new(g_str_hash, g_str_equal);
        for (i = 0; i < pl->entries->len; i++) {
            PlEntry *e = pl->entries->pdata[i];
            if (e->title)
                g_hash_table_add(t, e->title);
        }
        many = pl->entries->len > 1 && g_hash_table_size(t) > 1;
        g_hash_table_destroy(t);
        if (!many) {
            bat_open(files->data, TRUE);
            goto out;
        }
    }
    for (l = others; l; l = l->next)
        bat_open(l->data, l->next == NULL && !entries->len);
    if (!entries->len)
        goto out;

    how = ask_add_or_replace(entries->len);
    if (how == IMPORT_CANCEL)
        goto out;
    if (how == IMPORT_REPLACE) {
        if (current_iter(&it))
            gtk_tree_model_get(GTK_TREE_MODEL(W.store), &it, ST_URI, &cur, -1);
        stations_backup();
        set_current(NULL);
        gtk_list_store_clear(W.store);
    }
    for (i = 0; i < entries->len; i++) {
        PlEntry *e = entries->pdata[i];
        if (stations_find(W.store, e->uri, &it)) {
            already++;
        } else {
            stations_append_entry(W.store, &it, e);
            want_logo(&it, FALSE);
            added++;
        }
        if (!have_first) {
            first = it;
            have_first = TRUE;
        }
    }
    stations_save(W.store);
    if (how == IMPORT_REPLACE) {
        /* la que sonaba sigue siendo la actual, si está en la lista nueva */
        if (cur && stations_find(W.store, cur, &it)) {
            set_current(&it);
            select_iter(&it);
        } else {
            player_open(W.player, NULL);
            if (have_first)
                select_iter(&first);
        }
    } else if (have_first) {
        select_iter(&first);
    }
    if (already)
        msg = g_strdup_printf(ngettext("%u station imported (%u were already in the list).",
                                       "%u stations imported (%u were already in the list).", added),
                              added, already);
    else
        msg = g_strdup_printf(ngettext("%u station imported.", "%u stations imported.", added), added);
    update_all();   /* antes del aviso: si no hay nada sonando, lo escondería */
    show_info(GTK_MESSAGE_INFO, msg);
    g_free(msg);
out:
    g_free(cur);
    g_ptr_array_free(entries, TRUE);
    g_slist_free_full(lists, (GDestroyNotify)playlist_free);
    g_slist_free(others);
}

static void
a_import(GtkAction *a, gpointer data)
{
    GtkWidget *d;
    GSList    *files;

    d = gtk_file_chooser_dialog_new(_("Import a List of Stations"), GTK_WINDOW(W.win),
                                    GTK_FILE_CHOOSER_ACTION_OPEN,
                                    GTK_STOCK_CANCEL, GTK_RESPONSE_CANCEL,
                                    GTK_STOCK_OPEN, GTK_RESPONSE_ACCEPT, NULL);
    gtk_file_chooser_set_select_multiple(GTK_FILE_CHOOSER(d), TRUE);
    if (prefs.last_dir)
        gtk_file_chooser_set_current_folder(GTK_FILE_CHOOSER(d), prefs.last_dir);
    add_list_filters(d, FALSE);
    if (gtk_dialog_run(GTK_DIALOG(d)) == GTK_RESPONSE_ACCEPT) {
        g_free(prefs.last_dir);
        prefs.last_dir = gtk_file_chooser_get_current_folder(GTK_FILE_CHOOSER(d));
        files = gtk_file_chooser_get_filenames(GTK_FILE_CHOOSER(d));
        gtk_widget_destroy(d);
        import_files(files);
        g_slist_free_full(files, g_free);
        return;
    }
    gtk_widget_destroy(d);
}

static void
a_export(GtkAction *a, gpointer data)
{
    GtkWidget *d;
    int        n = gtk_tree_model_iter_n_children(GTK_TREE_MODEL(W.store), NULL);

    if (!n) {
        show_info(GTK_MESSAGE_INFO, _("The list is empty: there is nothing to export."));
        return;
    }
    d = gtk_file_chooser_dialog_new(_("Export the List of Stations"), GTK_WINDOW(W.win),
                                    GTK_FILE_CHOOSER_ACTION_SAVE,
                                    GTK_STOCK_CANCEL, GTK_RESPONSE_CANCEL,
                                    GTK_STOCK_SAVE, GTK_RESPONSE_ACCEPT, NULL);
    gtk_file_chooser_set_do_overwrite_confirmation(GTK_FILE_CHOOSER(d), TRUE);
    gtk_file_chooser_set_current_folder(GTK_FILE_CHOOSER(d),
                                        prefs.last_dir ? prefs.last_dir : g_get_home_dir());
    gtk_file_chooser_set_current_name(GTK_FILE_CHOOSER(d), _("radios.m3u"));
    add_list_filters(d, TRUE);
    if (gtk_dialog_run(GTK_DIALOG(d)) == GTK_RESPONSE_ACCEPT) {
        char   *path = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(d));
        PlKind  k = playlist_kind_from_name(path);
        GError *err = NULL;

        if (k == PL_NONE) {   /* sin extensión conocida: la del tipo elegido abajo */
            GtkFileFilter *f = gtk_file_chooser_get_filter(GTK_FILE_CHOOSER(d));
            char          *p2;
            k = f ? GPOINTER_TO_INT(g_object_get_data(G_OBJECT(f), "kind")) : PL_M3U;
            if (k == PL_NONE)
                k = PL_M3U;
            p2 = g_strconcat(path, k == PL_PLS ? ".pls" : k == PL_XSPF ? ".xspf" : ".m3u", NULL);
            g_free(path);
            path = p2;
        }
        g_free(prefs.last_dir);
        prefs.last_dir = g_path_get_dirname(path);
        if (stations_export(W.store, path, k, &err)) {
            char *base = g_path_get_basename(path);
            char *msg = g_strdup_printf(ngettext("%d station exported to %s.",
                                                 "%d stations exported to %s.", n), n, base);
            show_info(GTK_MESSAGE_INFO, msg);
            g_free(msg);
            g_free(base);
        } else {
            show_info(GTK_MESSAGE_ERROR, err->message);
            g_error_free(err);
        }
        g_free(path);
    }
    gtk_widget_destroy(d);
}

static void
quit(void)
{
    if (!(gdk_window_get_state(gtk_widget_get_window(W.win)) &
          (GDK_WINDOW_STATE_MAXIMIZED | GDK_WINDOW_STATE_FULLSCREEN))) {
        if (prefs.layout == LAYOUT_HORIZONTAL)
            gtk_window_get_size(GTK_WINDOW(W.win), &prefs.width, &prefs.height);
        else
            gtk_window_get_size(GTK_WINDOW(W.win), &prefs.vwidth, &prefs.vheight);
    }
    if (W.paned)
        prefs.paned = gtk_paned_get_position(GTK_PANED(W.paned));
    prefs_save();
    record_stop();
    player_stop(W.player);
    single_cleanup();
    gtk_main_quit();
}

/* ---- grabar ------------------------------------------------------- */

static char *
human_size(gint64 b)
{
    if (b < 1024 * 1024)
        return g_strdup_printf(_("%.0f kB"), b / 1024.0);
    return g_strdup_printf(_("%.1f MB"), b / 1048576.0);
}

static gboolean
rec_tick(gpointer data)
{
    int    secs;
    gint64 bytes;
    char  *path, *size, *t;

    if (!record_active()) {
        W.rec_timer = 0;
        return FALSE;
    }
    record_status(&secs, &bytes, &path, NULL);
    size = human_size(bytes);
    t = g_strdup_printf("<span foreground='#c01818'>●</span> %02d:%02d:%02d · %s",
                        secs / 3600, secs / 60 % 60, secs % 60, size);
    gtk_label_set_markup(GTK_LABEL(W.rec_label), t);
    if (path)
        gtk_widget_set_tooltip_text(W.rec_label, path);
    g_free(t);
    g_free(size);
    g_free(path);
    return TRUE;
}

static void
rec_show_stopped(const char *error)
{
    char *path, *t;

    record_status(NULL, NULL, &path, NULL);
    if (error) {
        show_info(GTK_MESSAGE_WARNING, error);
        gtk_label_set_text(GTK_LABEL(W.rec_label), _("Not recording"));
    } else if (path) {
        char *base = g_path_get_basename(path);
        t = g_strdup_printf(_("Saved: %s"), base);
        gtk_label_set_text(GTK_LABEL(W.rec_label), t);
        gtk_widget_set_tooltip_text(W.rec_label, path);
        g_free(t);
        g_free(base);
    } else {
        gtk_label_set_text(GTK_LABEL(W.rec_label), _("Not recording"));
    }
    g_free(path);
}

static void
set_record_toggle(gboolean on)
{
    W.syncing = TRUE;
    gtk_toggle_action_set_active(GTK_TOGGLE_ACTION(act("Record")), on);
    W.syncing = FALSE;
}

/* terminó sola: se cortó del todo, disco lleno… */
static void
on_record_done(gpointer data)
{
    char *err;

    record_status(NULL, NULL, NULL, &err);
    set_record_toggle(FALSE);
    rec_show_stopped(err);
    g_free(err);
    update_all();
}

static void
stop_recording(void)
{
    record_stop();
    set_record_toggle(FALSE);
    rec_show_stopped(NULL);
    update_all();
}

static void
a_record(GtkToggleAction *a, gpointer data)
{
    GError     *err = NULL;
    const char *uri;
    char       *name;

    if (W.syncing)
        return;
    if (!gtk_toggle_action_get_active(a)) {
        stop_recording();
        return;
    }
    uri = player_stream_uri(W.player);
    if (!uri) {
        set_record_toggle(FALSE);
        show_info(GTK_MESSAGE_INFO, _("Put on a station first: what is playing gets recorded."));
        return;
    }
    name = NULL;
    {
        GtkTreeIter it;
        if (current_iter(&it))
            gtk_tree_model_get(GTK_TREE_MODEL(W.store), &it, ST_NAME, &name, -1);
    }
    if (!record_start(uri, name, player_codec(W.player), on_record_done, NULL, &err)) {
        set_record_toggle(FALSE);
        show_info(GTK_MESSAGE_WARNING, err->message);
        g_error_free(err);
    } else {
        rec_tick(NULL);
        if (!W.rec_timer)
            W.rec_timer = g_timeout_add_seconds(1, rec_tick, NULL);
    }
    g_free(name);
    update_all();
}

static void
a_open_recordings(GtkAction *a, gpointer data)
{
    char *uri;

    g_mkdir_with_parents(record_dir(), 0755);
    uri = g_filename_to_uri(record_dir(), NULL, NULL);
    open_link(uri);
    g_free(uri);
}

/* ---- el ícono de una radio ------------------------------------------- */

static void
refresh_logo_rows(const char *uri)
{
    GtkTreeIter it;
    gboolean    valid = gtk_tree_model_get_iter_first(GTK_TREE_MODEL(W.store), &it);

    while (valid) {
        char *u;
        gtk_tree_model_get(GTK_TREE_MODEL(W.store), &it, ST_URI, &u, -1);
        if (g_strcmp0(u, uri) == 0) {
            GdkPixbuf *pb = logos_get(uri, 24);
            gtk_list_store_set(W.store, &it, ST_LOGO, pb, -1);
            if (pb)
                g_object_unref(pb);
        }
        g_free(u);
        valid = gtk_tree_model_iter_next(GTK_TREE_MODEL(W.store), &it);
    }
    set_logo();
}

static void
on_logo_ready(const char *uri, gpointer data)
{
    refresh_logo_rows(uri);
}

static void
update_preview(GtkFileChooser *fc, gpointer data)
{
    GtkWidget *img = data;
    char      *f = gtk_file_chooser_get_preview_filename(fc);
    GdkPixbuf *pb = f ? gdk_pixbuf_new_from_file_at_size(f, 96, 96, NULL) : NULL;

    gtk_image_set_from_pixbuf(GTK_IMAGE(img), pb);
    gtk_file_chooser_set_preview_widget_active(fc, pb != NULL);
    if (pb)
        g_object_unref(pb);
    g_free(f);
}

static void
a_choose_icon(GtkAction *a, gpointer data)
{
    GtkTreeIter    it;
    GtkWidget     *d, *preview;
    GtkFileFilter *f;
    char          *uri, *name, *title;

    if (!selected_iter(&it) && !current_iter(&it))
        return;
    gtk_tree_model_get(GTK_TREE_MODEL(W.store), &it, ST_URI, &uri, ST_NAME, &name, -1);
    title = g_strdup_printf(_("Icon for «%s»"), name);
    d = gtk_file_chooser_dialog_new(title, GTK_WINDOW(W.win), GTK_FILE_CHOOSER_ACTION_OPEN,
                                    GTK_STOCK_CANCEL, GTK_RESPONSE_CANCEL,
                                    GTK_STOCK_OPEN, GTK_RESPONSE_ACCEPT, NULL);
    g_free(title);
    f = gtk_file_filter_new();
    gtk_file_filter_set_name(f, _("Images"));
    gtk_file_filter_add_pixbuf_formats(f);
    gtk_file_chooser_add_filter(GTK_FILE_CHOOSER(d), f);
    preview = gtk_image_new();
    gtk_file_chooser_set_preview_widget(GTK_FILE_CHOOSER(d), preview);
    g_signal_connect(d, "update-preview", G_CALLBACK(update_preview), preview);
    if (prefs.last_dir)
        gtk_file_chooser_set_current_folder(GTK_FILE_CHOOSER(d), prefs.last_dir);
    if (gtk_dialog_run(GTK_DIALOG(d)) == GTK_RESPONSE_ACCEPT) {
        char   *file = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(d));
        GError *err = NULL;
        g_free(prefs.last_dir);
        prefs.last_dir = gtk_file_chooser_get_current_folder(GTK_FILE_CHOOSER(d));
        if (logos_set_custom(uri, file, &err)) {
            refresh_logo_rows(uri);
        } else {
            show_info(GTK_MESSAGE_WARNING, err ? err->message : file);
            g_clear_error(&err);
        }
        g_free(file);
    }
    gtk_widget_destroy(d);
    g_free(uri);
    g_free(name);
}

static void
a_remove_icon(GtkAction *a, gpointer data)
{
    GtkTreeIter it;
    char       *uri;

    if (!selected_iter(&it) && !current_iter(&it))
        return;
    gtk_tree_model_get(GTK_TREE_MODEL(W.store), &it, ST_URI, &uri, -1);
    logos_remove_custom(uri);
    refresh_logo_rows(uri);
    want_logo(&it, TRUE);    /* el de la radio, si tiene */
    g_free(uri);
}

/* ---- las dos disposiciones ----------------------------------------- */

static void apply_layout(void);
static gboolean *show_eq_pref(void);

static void
a_layout(GtkRadioAction *a, GtkRadioAction *cur, gpointer data)
{
    BatLayout l = gtk_radio_action_get_current_value(cur);

    if (W.syncing || l == prefs.layout)
        return;
    /* el tamaño de la que se deja, y el de la que viene */
    if (!(gdk_window_get_state(gtk_widget_get_window(W.win)) & GDK_WINDOW_STATE_MAXIMIZED)) {
        if (prefs.layout == LAYOUT_HORIZONTAL)
            gtk_window_get_size(GTK_WINDOW(W.win), &prefs.width, &prefs.height);
        else
            gtk_window_get_size(GTK_WINDOW(W.win), &prefs.vwidth, &prefs.vheight);
    }
    if (W.paned)
        prefs.paned = gtk_paned_get_position(GTK_PANED(W.paned));
    prefs.layout = l;
    apply_layout();
    if (l == LAYOUT_HORIZONTAL)
        gtk_window_resize(GTK_WINDOW(W.win), prefs.width, prefs.height);
    else
        gtk_window_resize(GTK_WINDOW(W.win), prefs.vwidth, prefs.vheight);
}

static void
on_spectrum_data(const float *db, int n, gpointer data)
{
    spectrum_push(W.spectrum, db, n);
}

static void
a_show_spectrum(GtkToggleAction *a, gpointer data)
{
    prefs.show_spectrum = gtk_toggle_action_get_active(a);
    gtk_widget_set_visible(W.spectrum, prefs.show_spectrum);
    /* apagado, GStreamer ni lo calcula */
    player_set_spectrum(W.player, prefs.show_spectrum ? on_spectrum_data : NULL, NULL);
}

/* el ecualizador se recuerda aparte en cada disposición: en la vertical,
 * de entrada no está (le quitaría lugar a la lista) */
static gboolean *
show_eq_pref(void)
{
    return prefs.layout == LAYOUT_HORIZONTAL ? &prefs.show_eq : &prefs.show_eq_v;
}

static void
a_show_eq(GtkToggleAction *a, gpointer data)
{
    if (W.syncing)
        return;
    *show_eq_pref() = gtk_toggle_action_get_active(a);
    gtk_widget_set_visible(W.eqpanel, *show_eq_pref());
}

static void a_quit(GtkAction *a, gpointer d) { quit(); }

static void
a_shortcuts(GtkAction *a, gpointer data)
{
    shortcuts_show(GTK_WINDOW(W.win), W.menubar);
}

static void
a_about(GtkAction *a, gpointer data)
{
    /* toda la información en el recuadro principal, igual en toda la
     * familia: sin botones de créditos ni de licencia */
    char *info = g_strdup_printf("%s\n%s", "Copyright © 2026 Santiago Roland Alvarez (@asterismo)",
                                 _("License: GNU GPL version 3 or later"));
    /* el logo grande (el animal con su objeto), no el ícono de la ventana */
    GdkPixbuf *logo = gtk_icon_theme_load_icon(gtk_icon_theme_get_default(), "batradio-logo",
                                               128, 0, NULL);
    gtk_show_about_dialog(GTK_WINDOW(W.win),
        "program-name", BAT_NAME,
        "version", BAT_VERSION,
        "logo", logo,
        "comments", _("The bat lives by listening.\n"
                      "A lightweight internet radio player in GTK2."),
        "copyright", info,
        "website", "https://github.com/asterismo",
        "website-label", "github.com/asterismo",
        NULL);
    if (logo)
        g_object_unref(logo);
    g_free(info);
}

/* ---- la lista: filtrar, editar, ordenar ------------------------------ */

static void
schedule_save(void)
{
    stations_save(W.store);
}

/* ¿se ve con el estilo elegido y lo que se busca? */
static gboolean
row_visible(GtkTreeModel *m, GtkTreeIter *it, gpointer data)
{
    char       *name, *genre;
    const char *text = W.search ? gtk_entry_get_text(GTK_ENTRY(W.search)) : "";
    gboolean    ok = TRUE;

    gtk_tree_model_get(m, it, ST_NAME, &name, ST_GENRE, &genre, -1);
    if (W.style && g_strcmp0(genre ? genre : "", W.style) != 0)
        ok = FALSE;
    if (ok && text && *text) {
        char *t = g_utf8_casefold(text, -1);
        char *n = g_utf8_casefold(name ? name : "", -1);
        char *g = g_utf8_casefold(genre ? genre : "", -1);
        ok = strstr(n, t) || strstr(g, t);
        g_free(t);
        g_free(n);
        g_free(g);
    }
    g_free(name);
    g_free(genre);
    return ok;
}

/* La lista entera (se puede reordenar arrastrando) o filtrada */
static void
apply_filter(void)
{
    const char *text = gtk_entry_get_text(GTK_ENTRY(W.search));
    GtkTreeIter sel;
    gboolean    had = selected_iter(&sel);

    if (!W.style && !*text) {
        if (filtered())
            gtk_tree_view_set_model(GTK_TREE_VIEW(W.list), GTK_TREE_MODEL(W.store));
        gtk_tree_view_set_reorderable(GTK_TREE_VIEW(W.list), TRUE);
    } else {
        if (!W.filter) {
            W.filter = gtk_tree_model_filter_new(GTK_TREE_MODEL(W.store), NULL);
            gtk_tree_model_filter_set_visible_func(GTK_TREE_MODEL_FILTER(W.filter), row_visible,
                                                   NULL, NULL);
        }
        gtk_tree_model_filter_refilter(GTK_TREE_MODEL_FILTER(W.filter));
        if (!filtered())
            gtk_tree_view_set_model(GTK_TREE_VIEW(W.list), W.filter);
        gtk_tree_view_set_reorderable(GTK_TREE_VIEW(W.list), FALSE);
    }
    if (had || current_iter(&sel))
        select_iter(&sel);
}

/* El combo de estilos: «Todos los estilos (32)», «Jazz (3)»… */
static void
refresh_styles(void)
{
    GHashTable *count = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    GList      *keys, *k;
    GtkTreeIter it;
    gboolean    valid = gtk_tree_model_get_iter_first(GTK_TREE_MODEL(W.store), &it);
    int         total = 0, i, active = 0, n;
    char       *t;

    if (!W.style_combo)
        return;
    while (valid) {
        char *g;
        gtk_tree_model_get(GTK_TREE_MODEL(W.store), &it, ST_GENRE, &g, -1);
        n = GPOINTER_TO_INT(g_hash_table_lookup(count, g ? g : ""));
        g_hash_table_replace(count, g ? g : g_strdup(""), GINT_TO_POINTER(n + 1));
        total++;
        valid = gtk_tree_model_iter_next(GTK_TREE_MODEL(W.store), &it);
    }
    W.syncing = TRUE;
    for (i = (int)W.style_keys->len - 1; i >= 0; i--)
        gtk_combo_box_remove_text(GTK_COMBO_BOX(W.style_combo), i);
    g_ptr_array_set_size(W.style_keys, 0);
    t = g_strdup_printf(_("All styles (%d)"), total);
    gtk_combo_box_append_text(GTK_COMBO_BOX(W.style_combo), t);
    g_ptr_array_add(W.style_keys, NULL);
    g_free(t);
    keys = g_list_sort(g_hash_table_get_keys(count), (GCompareFunc)g_utf8_collate);
    for (k = keys; k; k = k->next) {
        const char *g = k->data;
        n = GPOINTER_TO_INT(g_hash_table_lookup(count, g));
        t = g_strdup_printf("%s (%d)", *g ? g : _("No style"), n);
        gtk_combo_box_append_text(GTK_COMBO_BOX(W.style_combo), t);
        g_free(t);
        g_ptr_array_add(W.style_keys, g_strdup(g));
        if (W.style && g_str_equal(W.style, g))
            active = W.style_keys->len - 1;
    }
    g_list_free(keys);
    if (W.style && !active) {   /* el estilo elegido ya no está */
        g_free(W.style);
        W.style = NULL;
    }
    gtk_combo_box_set_active(GTK_COMBO_BOX(W.style_combo), active);
    W.syncing = FALSE;
    g_hash_table_destroy(count);
    apply_filter();
}

static void
on_style_combo(GtkComboBox *c, gpointer data)
{
    int i = gtk_combo_box_get_active(c);

    if (W.syncing || i < 0 || i >= (int)W.style_keys->len)
        return;
    g_free(W.style);
    W.style = g_strdup(W.style_keys->pdata[i]);
    apply_filter();
}

static void
on_search_changed(GtkEditable *e, gpointer data)
{
    apply_filter();
}

static void
on_search_icon(GtkEntry *e, GtkEntryIconPosition pos, GdkEvent *ev, gpointer data)
{
    gtk_entry_set_text(e, "");
}

static gboolean
on_search_key(GtkWidget *w, GdkEventKey *ev, gpointer data)
{
    if (ev->keyval == GDK_KEY_Escape) {
        gtk_entry_set_text(GTK_ENTRY(w), "");
        gtk_widget_grab_focus(W.list);
        return TRUE;
    }
    if (ev->keyval == GDK_KEY_Down || ev->keyval == GDK_KEY_Return || ev->keyval == GDK_KEY_KP_Enter) {
        gtk_widget_grab_focus(W.list);   /* a la lista, a elegir */
        return ev->keyval == GDK_KEY_Down;
    }
    return FALSE;
}

static void
a_find(GtkAction *a, gpointer data)
{
    gtk_widget_grab_focus(W.search);
}

/* Algo se agregó o se quitó (también al arrastrar para reordenar): se
 * guarda, se rehacen los estilos y la radio que suena sigue marcada. */
static gboolean
list_changed(gpointer data)
{
    GtkTreeIter it;

    W.list_idle = 0;
    if (!current_iter(&it) && player_location(W.player) &&
        stations_find(W.store, player_location(W.player), &it)) {
        GtkTreePath *path = gtk_tree_model_get_path(GTK_TREE_MODEL(W.store), &it);
        W.current = gtk_tree_row_reference_new(GTK_TREE_MODEL(W.store), path);
        gtk_tree_path_free(path);
    }
    schedule_save();
    refresh_styles();
    update_all();
    browser_list_changed();
    return FALSE;
}

static void
on_store_changed(void)
{
    if (!W.list_idle)
        W.list_idle = g_idle_add(list_changed, NULL);
}

/* Subir o bajar la elegida, entre las que se ven */
static void
move(int dir)
{
    GtkTreeModel *m = gtk_tree_view_get_model(GTK_TREE_VIEW(W.list));
    GtkTreeIter   it, v, nb, nbs;
    GtkTreePath  *path;
    gboolean      ok;

    if (!selected_iter(&it) || !to_view(&it, &v))
        return;
    if (dir < 0) {
        path = gtk_tree_model_get_path(m, &v);
        ok = gtk_tree_path_prev(path) && gtk_tree_model_get_iter(m, &nb, path);
        gtk_tree_path_free(path);
    } else {
        nb = v;
        ok = gtk_tree_model_iter_next(m, &nb);
    }
    if (!ok)
        return;
    to_store(&nb, &nbs);
    gtk_list_store_swap(W.store, &it, &nbs);
    schedule_save();
    select_iter(&it);
}

static void a_move_up(GtkAction *a, gpointer d)   { move(-1); }
static void a_move_down(GtkAction *a, gpointer d) { move(+1); }

typedef struct {
    int   pos;
    char *name, *genre;
} SortRow;

static int
cmp_name(gconstpointer a, gconstpointer b)
{
    const SortRow *x = a, *y = b;
    return g_utf8_collate(x->name, y->name);
}

static int
cmp_style(gconstpointer a, gconstpointer b)
{
    const SortRow *x = a, *y = b;
    int c;
    /* los que no tienen estilo, al final */
    if (!*x->genre != !*y->genre)
        return *x->genre ? -1 : 1;
    c = g_utf8_collate(x->genre, y->genre);
    return c ? c : g_utf8_collate(x->name, y->name);
}

static void
sort_list(GCompareFunc cmp, const char *question)
{
    int          n = gtk_tree_model_iter_n_children(GTK_TREE_MODEL(W.store), NULL), i;
    SortRow     *rows;
    int         *order;
    GtkTreeIter  it;
    GtkWidget   *d;
    int          r;

    if (n < 2)
        return;
    d = gtk_message_dialog_new(GTK_WINDOW(W.win), GTK_DIALOG_MODAL, GTK_MESSAGE_QUESTION,
                               GTK_BUTTONS_OK_CANCEL, "%s", question);
    gtk_message_dialog_format_secondary_text(GTK_MESSAGE_DIALOG(d),
        _("The order you have now is lost (you can still move each station with Alt+Up and Alt+Down, or by dragging it)."));
    r = gtk_dialog_run(GTK_DIALOG(d));
    gtk_widget_destroy(d);
    if (r != GTK_RESPONSE_OK)
        return;
    rows = g_new0(SortRow, n);
    order = g_new(int, n);
    gtk_tree_model_get_iter_first(GTK_TREE_MODEL(W.store), &it);
    for (i = 0; i < n; i++) {
        char *nm, *g;
        gtk_tree_model_get(GTK_TREE_MODEL(W.store), &it, ST_NAME, &nm, ST_GENRE, &g, -1);
        rows[i].pos = i;
        rows[i].name = g_utf8_casefold(nm ? nm : "", -1);
        rows[i].genre = g_utf8_casefold(g ? g : "", -1);
        g_free(nm);
        g_free(g);
        gtk_tree_model_iter_next(GTK_TREE_MODEL(W.store), &it);
    }
    qsort(rows, n, sizeof *rows, (int (*)(const void *, const void *))cmp);
    for (i = 0; i < n; i++) {
        order[i] = rows[i].pos;
        g_free(rows[i].name);
        g_free(rows[i].genre);
    }
    gtk_list_store_reorder(W.store, order);
    g_free(order);
    g_free(rows);
    schedule_save();
    if (current_iter(&it))
        select_iter(&it);
}

static void
a_sort_name(GtkAction *a, gpointer data)
{
    sort_list(cmp_name, _("Sort the whole list by name?"));
}

static void
a_sort_style(GtkAction *a, gpointer data)
{
    sort_list(cmp_style, _("Sort the whole list by style (and by name within each style)?"));
}

/* Los estilos que hay, para los combos de editar */
static void
fill_styles(GtkWidget *combo)
{
    guint i;
    for (i = 1; i < W.style_keys->len; i++)
        if (*(char *)W.style_keys->pdata[i])
            gtk_combo_box_append_text(GTK_COMBO_BOX(combo), W.style_keys->pdata[i]);
}

static void
a_rename_style(GtkAction *a, gpointer data)
{
    GtkWidget  *d, *entry, *box, *l;
    GtkTreeIter it;
    char       *old = W.style ? g_strdup(W.style) : NULL;
    int         changed = 0;
    gboolean    valid;

    if (!old && selected_iter(&it))
        gtk_tree_model_get(GTK_TREE_MODEL(W.store), &it, ST_GENRE, &old, -1);
    if (!old || !*old) {
        show_info(GTK_MESSAGE_INFO, _("Choose a style above the list (or a station that has one) to rename it."));
        g_free(old);
        return;
    }
    d = gtk_dialog_new_with_buttons(_("Rename a Style"), GTK_WINDOW(W.win),
                                    GTK_DIALOG_MODAL | GTK_DIALOG_NO_SEPARATOR,
                                    GTK_STOCK_CANCEL, GTK_RESPONSE_CANCEL,
                                    _("_Rename"), GTK_RESPONSE_OK, NULL);
    gtk_dialog_set_default_response(GTK_DIALOG(d), GTK_RESPONSE_OK);
    box = gtk_vbox_new(FALSE, 6);
    gtk_container_set_border_width(GTK_CONTAINER(box), 10);
    {
        char *t = g_strdup_printf(_("New name for «%s» (in all its stations):"), old);
        l = gtk_label_new(t);
        g_free(t);
    }
    gtk_misc_set_alignment(GTK_MISC(l), 0, .5);
    entry = gtk_entry_new();
    gtk_entry_set_text(GTK_ENTRY(entry), old);
    gtk_entry_set_activates_default(GTK_ENTRY(entry), TRUE);
    gtk_box_pack_start(GTK_BOX(box), l, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(box), entry, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(gtk_dialog_get_content_area(GTK_DIALOG(d))), box, TRUE, TRUE, 0);
    gtk_widget_show_all(d);
    if (gtk_dialog_run(GTK_DIALOG(d)) == GTK_RESPONSE_OK) {
        char *nw = g_strstrip(g_strdup(gtk_entry_get_text(GTK_ENTRY(entry))));
        valid = gtk_tree_model_get_iter_first(GTK_TREE_MODEL(W.store), &it);
        while (valid) {
            char *g;
            gtk_tree_model_get(GTK_TREE_MODEL(W.store), &it, ST_GENRE, &g, -1);
            if (g_strcmp0(g, old) == 0) {
                gtk_list_store_set(W.store, &it, ST_GENRE, nw, -1);
                changed++;
            }
            g_free(g);
            valid = gtk_tree_model_iter_next(GTK_TREE_MODEL(W.store), &it);
        }
        if (W.style && g_str_equal(W.style, old)) {
            g_free(W.style);
            W.style = *nw ? g_strdup(nw) : g_strdup("");
        }
        schedule_save();
        refresh_styles();
        update_all();
        g_free(nw);
    }
    gtk_widget_destroy(d);
    g_free(old);
}

/* ---- editar una radio ------------------------------------------------- */

typedef struct {
    GtkWidget *img;
    char      *uri;        /* la de antes */
    char      *new_icon;   /* el archivo elegido, o NULL */
    gboolean   drop_icon;  /* quitar el propio */
} EditCtx;

static void
edit_show_icon(EditCtx *e)
{
    GdkPixbuf *pb = NULL;

    if (e->new_icon)
        pb = gdk_pixbuf_new_from_file_at_size(e->new_icon, 48, 48, NULL);
    else if (!e->drop_icon)
        pb = logos_get(e->uri, 48);
    if (pb) {
        gtk_image_set_from_pixbuf(GTK_IMAGE(e->img), pb);
        g_object_unref(pb);
    } else {
        gtk_image_set_from_icon_name(GTK_IMAGE(e->img), "audio-x-generic", GTK_ICON_SIZE_DIALOG);
        gtk_image_set_pixel_size(GTK_IMAGE(e->img), 48);
    }
}

static void
edit_choose_icon(GtkButton *b, EditCtx *e)
{
    GtkWidget     *d, *preview;
    GtkFileFilter *f;

    d = gtk_file_chooser_dialog_new(_("Choose an Icon"), GTK_WINDOW(gtk_widget_get_toplevel(GTK_WIDGET(b))),
                                    GTK_FILE_CHOOSER_ACTION_OPEN,
                                    GTK_STOCK_CANCEL, GTK_RESPONSE_CANCEL,
                                    GTK_STOCK_OPEN, GTK_RESPONSE_ACCEPT, NULL);
    f = gtk_file_filter_new();
    gtk_file_filter_set_name(f, _("Images"));
    gtk_file_filter_add_pixbuf_formats(f);
    gtk_file_chooser_add_filter(GTK_FILE_CHOOSER(d), f);
    preview = gtk_image_new();
    gtk_file_chooser_set_preview_widget(GTK_FILE_CHOOSER(d), preview);
    g_signal_connect(d, "update-preview", G_CALLBACK(update_preview), preview);
    if (prefs.last_dir)
        gtk_file_chooser_set_current_folder(GTK_FILE_CHOOSER(d), prefs.last_dir);
    if (gtk_dialog_run(GTK_DIALOG(d)) == GTK_RESPONSE_ACCEPT) {
        g_free(e->new_icon);
        e->new_icon = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(d));
        e->drop_icon = FALSE;
        g_free(prefs.last_dir);
        prefs.last_dir = gtk_file_chooser_get_current_folder(GTK_FILE_CHOOSER(d));
        edit_show_icon(e);
    }
    gtk_widget_destroy(d);
}

static void
edit_drop_icon(GtkButton *b, EditCtx *e)
{
    g_free(e->new_icon);
    e->new_icon = NULL;
    e->drop_icon = TRUE;
    edit_show_icon(e);
}

static void
a_edit(GtkAction *a, gpointer data)
{
    GtkTreeIter it, other;
    GtkWidget  *d, *table, *name, *url, *genre, *home, *l, *hb, *b;
    EditCtx     e = { 0 };
    char       *n0, *g0, *h0;
    int         row = 0;
    gboolean    is_current = FALSE;

    if (!selected_iter(&it) && !current_iter(&it))
        return;
    {
        GtkTreeIter cur;
        if (current_iter(&cur)) {
            GtkTreePath *p1 = gtk_tree_model_get_path(GTK_TREE_MODEL(W.store), &it);
            GtkTreePath *p2 = gtk_tree_model_get_path(GTK_TREE_MODEL(W.store), &cur);
            is_current = gtk_tree_path_compare(p1, p2) == 0;
            gtk_tree_path_free(p1);
            gtk_tree_path_free(p2);
        }
    }
    gtk_tree_model_get(GTK_TREE_MODEL(W.store), &it, ST_NAME, &n0, ST_URI, &e.uri, ST_GENRE, &g0,
                       ST_HOMEPAGE, &h0, -1);

    d = gtk_dialog_new_with_buttons(_("Edit the Station"), GTK_WINDOW(W.win),
                                    GTK_DIALOG_MODAL | GTK_DIALOG_NO_SEPARATOR,
                                    GTK_STOCK_CANCEL, GTK_RESPONSE_CANCEL,
                                    GTK_STOCK_SAVE, GTK_RESPONSE_OK, NULL);
    gtk_dialog_set_default_response(GTK_DIALOG(d), GTK_RESPONSE_OK);
    table = gtk_table_new(5, 2, FALSE);
    gtk_container_set_border_width(GTK_CONTAINER(table), 10);
    gtk_table_set_row_spacings(GTK_TABLE(table), 6);
    gtk_table_set_col_spacings(GTK_TABLE(table), 8);

    name = gtk_entry_new();
    gtk_entry_set_text(GTK_ENTRY(name), n0 ? n0 : "");
    url = gtk_entry_new();
    gtk_entry_set_text(GTK_ENTRY(url), e.uri);
    gtk_entry_set_width_chars(GTK_ENTRY(url), 46);
    genre = gtk_combo_box_entry_new_text();
    fill_styles(genre);
    gtk_entry_set_text(GTK_ENTRY(gtk_bin_get_child(GTK_BIN(genre))), g0 ? g0 : "");
    home = gtk_entry_new();
    gtk_entry_set_text(GTK_ENTRY(home), h0 ? h0 : "");
    gtk_widget_set_tooltip_text(home, _("The station's web page; its icon is taken from there if it has none of its own"));
    gtk_entry_set_activates_default(GTK_ENTRY(name), TRUE);
    gtk_entry_set_activates_default(GTK_ENTRY(url), TRUE);
    gtk_entry_set_activates_default(GTK_ENTRY(home), TRUE);
    gtk_entry_set_activates_default(GTK_ENTRY(gtk_bin_get_child(GTK_BIN(genre))), TRUE);

    hb = gtk_hbox_new(FALSE, 6);
    e.img = gtk_image_new();
    edit_show_icon(&e);
    gtk_box_pack_start(GTK_BOX(hb), e.img, FALSE, FALSE, 0);
    b = gtk_button_new_with_mnemonic(_("_Choose…"));
    g_signal_connect(b, "clicked", G_CALLBACK(edit_choose_icon), &e);
    gtk_box_pack_start(GTK_BOX(hb), b, FALSE, FALSE, 0);
    b = gtk_button_new_with_mnemonic(_("_Remove Mine"));
    gtk_widget_set_tooltip_text(b, _("Back to the station's own icon, if it has one"));
    gtk_widget_set_sensitive(b, logos_has_custom(e.uri));
    g_signal_connect(b, "clicked", G_CALLBACK(edit_drop_icon), &e);
    gtk_box_pack_start(GTK_BOX(hb), b, FALSE, FALSE, 0);

#define ROW(text, w) \
    l = gtk_label_new_with_mnemonic(text); \
    gtk_misc_set_alignment(GTK_MISC(l), 0, .5); \
    gtk_label_set_mnemonic_widget(GTK_LABEL(l), w); \
    gtk_table_attach(GTK_TABLE(table), l, 0, 1, row, row + 1, GTK_FILL, GTK_FILL, 0, 0); \
    gtk_table_attach(GTK_TABLE(table), w, 1, 2, row, row + 1, GTK_EXPAND | GTK_FILL, 0, 0, 0); \
    row++;
    ROW(_("_Name:"), name);
    ROW(_("_Address:"), url);
    ROW(_("_Style:"), genre);
    ROW(_("_Web page:"), home);
    ROW(_("_Icon:"), hb);
#undef ROW
    gtk_box_pack_start(GTK_BOX(gtk_dialog_get_content_area(GTK_DIALOG(d))), table, TRUE, TRUE, 0);
    gtk_widget_show_all(d);

    while (gtk_dialog_run(GTK_DIALOG(d)) == GTK_RESPONSE_OK) {
        char *n = g_strstrip(g_strdup(gtk_entry_get_text(GTK_ENTRY(name))));
        char *u = g_strstrip(g_strdup(gtk_entry_get_text(GTK_ENTRY(url))));
        char *g = g_strstrip(g_strdup(gtk_entry_get_text(GTK_ENTRY(gtk_bin_get_child(GTK_BIN(genre))))));
        char *h = g_strstrip(g_strdup(gtk_entry_get_text(GTK_ENTRY(home))));
        gboolean uri_changed;

        if (*u && !strstr(u, "://") && !g_file_test(u, G_FILE_TEST_EXISTS)) {
            char *t = g_strconcat("http://", u, NULL);
            g_free(u);
            u = t;
        }
        uri_changed = g_strcmp0(u, e.uri) != 0;
        if (!*u || (uri_changed && stations_find(W.store, u, &other))) {
            show_info(GTK_MESSAGE_WARNING, *u ? _("That address is already in the list.")
                                              : _("The station needs an address."));
            gtk_widget_grab_focus(url);
            g_free(n); g_free(u); g_free(g); g_free(h);
            continue;
        }
        if (uri_changed)
            logos_rename(e.uri, u);
        gtk_list_store_set(W.store, &it, ST_NAME, *n ? n : n0, ST_AUTO, FALSE, ST_URI, u,
                           ST_GENRE, g, ST_HOMEPAGE, *h ? h : NULL, -1);
        if (e.new_icon) {
            GError *err = NULL;
            if (!logos_set_custom(u, e.new_icon, &err)) {
                show_info(GTK_MESSAGE_WARNING, err ? err->message : e.new_icon);
                g_clear_error(&err);
            }
        } else if (e.drop_icon) {
            logos_remove_custom(u);
        }
        refresh_logo_rows(u);
        want_logo(&it, e.drop_icon || g_strcmp0(h, h0) != 0);
        if (is_current && uri_changed) {
            if (player_active(W.player))
                play_iter(&it);
            else
                player_open(W.player, u);
        }
        schedule_save();
        refresh_styles();
        update_all();
        g_free(n); g_free(u); g_free(g); g_free(h);
        break;
    }
    gtk_widget_destroy(d);
    g_free(e.uri);
    g_free(e.new_icon);
    g_free(n0);
    g_free(g0);
    g_free(h0);
}

static const GtkActionEntry entries[] = {
    { "RadioMenu", NULL, N_("_Radio"), NULL, NULL, NULL },
    { "PlayMenu",  NULL, N_("_Playback"), NULL, NULL, NULL },
    { "ViewMenu",  NULL, N_("_View"), NULL, NULL, NULL },
    { "HelpMenu",  NULL, N_("_Help"), NULL, NULL, NULL },

    { "Browse",  GTK_STOCK_FIND,   N_("_Search Stations on the Internet…"), "<control>B", N_("Look for stations in Radio Browser and add them with one click"), G_CALLBACK(a_browse) },
    { "AddUrl",  GTK_STOCK_ADD,    N_("_Add a Station…"), "<control>L", N_("Add a station by its address and listen to it"), G_CALLBACK(a_add_url) },
    { "Open",    GTK_STOCK_OPEN,   N_("_Import a List…"), "<control>O", N_("Add the stations of a .m3u, .pls or .xspf file, or replace your list with them"), G_CALLBACK(a_import) },
    { "Export",  GTK_STOCK_SAVE_AS, N_("_Export the List…"), "<shift><control>S", N_("Save your list of stations as .m3u, .pls or .xspf"), G_CALLBACK(a_export) },
    { "CopyUri", GTK_STOCK_COPY,   N_("Copy the A_ddress"), "", N_("Copy the address of the chosen station"), G_CALLBACK(a_copy_uri) },
    { "Remove",  GTK_STOCK_REMOVE, N_("_Remove from the List"), "Delete", N_("Remove the chosen station from the list"), G_CALLBACK(a_remove) },
    { "Quit",    GTK_STOCK_QUIT,   N_("_Quit"), "<control>Q", NULL, G_CALLBACK(a_quit) },

    { "PlayStop",  GTK_STOCK_MEDIA_PLAY,     N_("_Play"), "<control>space", NULL, G_CALLBACK(a_play_stop) },
    { "Reconnect", GTK_STOCK_REFRESH,        N_("_Reconnect"), "F5", N_("Connect to the station again"), G_CALLBACK(a_reconnect) },
    { "Prev",      GTK_STOCK_MEDIA_PREVIOUS, N_("Pre_vious Station"), "<control>Left", N_("Listen to the previous station of the list"), G_CALLBACK(a_prev) },
    { "Next",      GTK_STOCK_MEDIA_NEXT,     N_("Ne_xt Station"), "<control>Right", N_("Listen to the next station of the list"), G_CALLBACK(a_next) },
    { "VolUp",     NULL, N_("_Louder"), "<control>Up", NULL, G_CALLBACK(a_vol_up) },
    { "VolDown",   NULL, N_("_Softer"), "<control>Down", NULL, G_CALLBACK(a_vol_down) },
    { "CopyTitle", GTK_STOCK_COPY, N_("_Copy the Song Title"), "<control>C", N_("Copy what is playing, to look it up"), G_CALLBACK(a_copy_title) },

    { "OpenRecordings", GTK_STOCK_DIRECTORY, N_("Open the Recordings _Folder"), NULL, N_("Where the recordings are saved"), G_CALLBACK(a_open_recordings) },
    { "ChooseIcon", NULL, N_("Choose an _Icon…"), NULL, N_("An image of yours for this station"), G_CALLBACK(a_choose_icon) },
    { "RemoveIcon", NULL, N_("Remove My Icon"), NULL, N_("Back to the station's own icon, if it has one"), G_CALLBACK(a_remove_icon) },
    { "LayoutMenu", NULL, N_("_Layout"), NULL, NULL, NULL },
    { "ListMenu",   NULL, N_("_List"), NULL, NULL, NULL },
    { "Edit",       GTK_STOCK_EDIT, N_("_Edit the Station…"), "F2", N_("Name, address, style, web page and icon"), G_CALLBACK(a_edit) },
    { "MoveUp",     GTK_STOCK_GO_UP, N_("Move _Up"), "<alt>Up", N_("Move the station up in the list (you can also drag it)"), G_CALLBACK(a_move_up) },
    { "MoveDown",   GTK_STOCK_GO_DOWN, N_("Move _Down"), "<alt>Down", N_("Move the station down in the list"), G_CALLBACK(a_move_down) },
    { "SortName",   GTK_STOCK_SORT_ASCENDING, N_("Sort by _Name"), NULL, NULL, G_CALLBACK(a_sort_name) },
    { "SortStyle",  NULL, N_("Sort by _Style"), NULL, NULL, G_CALLBACK(a_sort_style) },
    { "RenameStyle", NULL, N_("_Rename the Style…"), NULL, N_("Change the name of a style in all its stations"), G_CALLBACK(a_rename_style) },
    { "Find",       GTK_STOCK_FIND, N_("_Find in the List"), "<control>F", N_("Show only the stations whose name or style has what you type"), G_CALLBACK(a_find) },

    { "Shortcuts", NULL,            N_("_Keyboard Shortcuts"), "F1", NULL, G_CALLBACK(a_shortcuts) },
    { "About",     GTK_STOCK_ABOUT, N_("_About"), NULL, NULL, G_CALLBACK(a_about) },
};

static const GtkToggleActionEntry toggles[] = {
    { "Mute", NULL, N_("_Mute"), "<control>M", N_("No sound (the radio keeps playing)"), G_CALLBACK(a_mute), FALSE },
    { "ToolbarCompact", NULL, N_("_Compact Toolbar"), TBSTYLE_ACCEL, N_("Only small icons in the toolbar, without the names"), NULL, FALSE },
    { "Record", GTK_STOCK_MEDIA_RECORD, N_("_Record"), "<control>R", N_("Record what is playing to a file, as it arrives"), G_CALLBACK(a_record), FALSE },
    { "ShowSpectrum", NULL, N_("_Spectrum"), "<control><alt>S", N_("The bars that move with the music"), G_CALLBACK(a_show_spectrum), TRUE },
    { "ShowEq", NULL, N_("_Equalizer"), "<control>E", N_("The 10-band graphic equalizer"), G_CALLBACK(a_show_eq), TRUE },
    { "ShowTray", NULL, N_("Icon in the System _Tray"), NULL, N_("BatRadio in the system tray, with its menu: play, stop, change station"), G_CALLBACK(a_show_tray), TRUE },
    { "CloseToTray", NULL, N_("C_losing the Window Keeps It in the Tray"), NULL, N_("Closing the window hides it and the radio keeps playing; Quit ends BatRadio"), G_CALLBACK(a_close_to_tray), TRUE },
};

static const GtkRadioActionEntry layouts[] = {
    { "LayoutH", NULL, N_("_Horizontal (Controls and List Side by Side)"), "<control><alt>1", NULL, LAYOUT_HORIZONTAL },
    { "LayoutV", NULL, N_("_Vertical (List Below)"), "<control><alt>2", NULL, LAYOUT_VERTICAL },
};

/* los que van solo en la barra compacta */
static const char *compact_only[] = { "Export", "SepC", "Remove", "CopyTitle", "Reconnect", NULL };

static const char *ui_xml =
"<ui>"
" <menubar name='Menu'>"
"  <menu action='RadioMenu'>"
"   <menuitem action='Browse'/><menuitem action='AddUrl'/>"
"   <separator/><menuitem action='Open'/><menuitem action='Export'/>"
"   <separator/><menuitem action='CopyUri'/><menuitem action='ChooseIcon'/><menuitem action='RemoveIcon'/>"
"   <menuitem action='Remove'/>"
"   <separator/><menuitem action='OpenRecordings'/>"
"   <separator/><menuitem action='Quit'/>"
"  </menu>"
"  <menu action='PlayMenu'>"
"   <menuitem action='PlayStop'/><menuitem action='Reconnect'/>"
"   <separator/><menuitem action='Prev'/><menuitem action='Next'/>"
"   <separator/><menuitem action='VolUp'/><menuitem action='VolDown'/><menuitem action='Mute'/>"
"   <separator/><menuitem action='Record'/><menuitem action='CopyTitle'/>"
"  </menu>"
"  <menu action='ListMenu'>"
"   <menuitem action='Edit'/><menuitem action='Find'/>"
"   <separator/><menuitem action='MoveUp'/><menuitem action='MoveDown'/>"
"   <separator/><menuitem action='SortName'/><menuitem action='SortStyle'/>"
"   <separator/><menuitem action='RenameStyle'/>"
"  </menu>"
"  <menu action='ViewMenu'>"
"   <menu action='LayoutMenu'><menuitem action='LayoutH'/><menuitem action='LayoutV'/></menu>"
"   <separator/><menuitem action='ShowSpectrum'/><menuitem action='ShowEq'/>"
"   <separator/><menuitem action='ToolbarCompact'/>"
"   <separator/><menuitem action='ShowTray'/><menuitem action='CloseToTray'/>"
"  </menu>"
"  <menu action='HelpMenu'><menuitem action='Shortcuts'/><menuitem action='About'/></menu>"
" </menubar>"
" <toolbar name='Toolbar'>"
"  <toolitem action='Prev'/><toolitem action='PlayStop'/><toolitem action='Next'/>"
"  <separator/><toolitem action='Record'/>"
"  <separator/><toolitem action='Browse'/><toolitem action='AddUrl'/><toolitem action='Open'/><toolitem action='Export'/>"
"  <separator name='SepC'/><toolitem action='Remove'/><toolitem action='CopyTitle'/>"
"  <toolitem action='Reconnect'/>"
"  <toolitem action='Mute'/>"
" </toolbar>"
" <popup name='ListMenu'>"
"  <menuitem action='PlayStop'/><separator/><menuitem action='Edit'/><menuitem action='CopyUri'/>"
"  <menuitem action='ChooseIcon'/><menuitem action='RemoveIcon'/><separator/><menuitem action='Remove'/>"
" </popup>"
"</ui>";

/* ---- la lista ------------------------------------------------------ */

static void
on_row_activated(GtkTreeView *tv, GtkTreePath *path, GtkTreeViewColumn *c, gpointer data)
{
    GtkTreeIter it, v;

    if (gtk_tree_model_get_iter(gtk_tree_view_get_model(tv), &v, path)) {
        to_store(&v, &it);
        play_iter(&it);
    }
}

static gboolean
on_list_button(GtkWidget *tv, GdkEventButton *ev, gpointer data)
{
    GtkTreePath *path;
    GtkWidget   *menu;

    if (ev->type != GDK_BUTTON_PRESS || ev->button != 3)
        return FALSE;
    if (gtk_tree_view_get_path_at_pos(GTK_TREE_VIEW(tv), ev->x, ev->y, &path, NULL, NULL, NULL)) {
        gtk_tree_view_set_cursor(GTK_TREE_VIEW(tv), path, NULL, FALSE);
        gtk_tree_path_free(path);
    }
    menu = gtk_ui_manager_get_widget(W.ui, "/ListMenu");
    gtk_menu_popup(GTK_MENU(menu), NULL, NULL, NULL, NULL, ev->button, ev->time);
    return TRUE;
}

static GtkWidget *
list_new(void)
{
    GtkWidget         *scroll, *bar, *box;
    GtkCellRenderer   *r;
    GtkTreeViewColumn *c;

    W.list = gtk_tree_view_new_with_model(GTK_TREE_MODEL(W.store));
    gtk_tree_view_set_rules_hint(GTK_TREE_VIEW(W.list), TRUE);
    gtk_tree_view_set_search_column(GTK_TREE_VIEW(W.list), ST_NAME);
    gtk_tree_view_set_enable_search(GTK_TREE_VIEW(W.list), TRUE);

    c = gtk_tree_view_column_new();
    gtk_tree_view_column_set_title(c, _("Station"));
    r = gtk_cell_renderer_pixbuf_new();
    g_object_set(r, "stock-size", GTK_ICON_SIZE_MENU, "width", 20, NULL);
    gtk_tree_view_column_pack_start(c, r, FALSE);
    gtk_tree_view_column_add_attribute(c, r, "stock-id", ST_ICON);
    r = gtk_cell_renderer_pixbuf_new();       /* el ícono de la radio */
    g_object_set(r, "width", 30, "height", 28, NULL);
    gtk_tree_view_column_pack_start(c, r, FALSE);
    gtk_tree_view_column_add_attribute(c, r, "pixbuf", ST_LOGO);
    r = gtk_cell_renderer_text_new();
    g_object_set(r, "ellipsize", PANGO_ELLIPSIZE_END, NULL);
    gtk_tree_view_column_pack_start(c, r, TRUE);
    gtk_tree_view_column_add_attribute(c, r, "text", ST_NAME);
    gtk_tree_view_column_set_expand(c, TRUE);
    gtk_tree_view_append_column(GTK_TREE_VIEW(W.list), c);

    r = gtk_cell_renderer_text_new();
    g_object_set(r, "foreground", "#6a6a6a", "ellipsize", PANGO_ELLIPSIZE_END, "width-chars", 12, NULL);
    c = gtk_tree_view_column_new_with_attributes(_("Style"), r, "text", ST_GENRE, NULL);
    gtk_tree_view_append_column(GTK_TREE_VIEW(W.list), c);

    g_signal_connect(W.list, "row-activated", G_CALLBACK(on_row_activated), NULL);
    g_signal_connect(W.list, "button-press-event", G_CALLBACK(on_list_button), NULL);
    gtk_tree_view_set_reorderable(GTK_TREE_VIEW(W.list), TRUE);   /* arrastrar para ordenar */
    g_signal_connect_swapped(W.store, "row-inserted", G_CALLBACK(on_store_changed), NULL);
    g_signal_connect_swapped(W.store, "row-deleted", G_CALLBACK(on_store_changed), NULL);

    scroll = gtk_scrolled_window_new(NULL, NULL);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_shadow_type(GTK_SCROLLED_WINDOW(scroll), GTK_SHADOW_IN);
    gtk_container_add(GTK_CONTAINER(scroll), W.list);

    /* arriba de la lista: el estilo (como carpetas) y buscar */
    bar = gtk_hbox_new(FALSE, 6);
    W.style_keys = g_ptr_array_new_with_free_func(g_free);
    W.style_combo = gtk_combo_box_new_text();
    gtk_widget_set_tooltip_text(W.style_combo, _("Show only the stations of one style"));
    g_signal_connect(W.style_combo, "changed", G_CALLBACK(on_style_combo), NULL);
    W.search = gtk_entry_new();
    gtk_entry_set_icon_from_stock(GTK_ENTRY(W.search), GTK_ENTRY_ICON_PRIMARY, GTK_STOCK_FIND);
    gtk_entry_set_icon_from_stock(GTK_ENTRY(W.search), GTK_ENTRY_ICON_SECONDARY, GTK_STOCK_CLEAR);
    gtk_entry_set_icon_tooltip_text(GTK_ENTRY(W.search), GTK_ENTRY_ICON_SECONDARY, _("Clear"));
    gtk_widget_set_tooltip_text(W.search, _("Find a station by its name or style (Ctrl+F)"));
    gtk_entry_set_width_chars(GTK_ENTRY(W.search), 12);
    g_signal_connect(W.search, "changed", G_CALLBACK(on_search_changed), NULL);
    g_signal_connect(W.search, "icon-press", G_CALLBACK(on_search_icon), NULL);
    g_signal_connect(W.search, "key-press-event", G_CALLBACK(on_search_key), NULL);
    gtk_box_pack_start(GTK_BOX(bar), W.style_combo, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(bar), W.search, TRUE, TRUE, 0);

    box = gtk_vbox_new(FALSE, 4);
    gtk_box_pack_start(GTK_BOX(box), bar, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(box), scroll, TRUE, TRUE, 0);
    refresh_styles();
    return box;
}

/* ---- arriba: lo que suena -------------------------------------------- */

static gboolean
on_header_scroll(GtkWidget *w, GdkEventScroll *ev, gpointer data)
{
    if (ev->direction == GDK_SCROLL_UP)
        set_volume(prefs.volume + .05);
    else if (ev->direction == GDK_SCROLL_DOWN)
        set_volume(prefs.volume - .05);
    return TRUE;
}

static GtkWidget *
header_new(void)
{
    GtkWidget *ebox = gtk_event_box_new(), *hbox, *vbox;

    hbox = gtk_hbox_new(FALSE, 12);
    gtk_container_set_border_width(GTK_CONTAINER(hbox), 8);
    W.logo = gtk_image_new();
    gtk_misc_set_alignment(GTK_MISC(W.logo), .5, 0);
    gtk_box_pack_start(GTK_BOX(hbox), W.logo, FALSE, FALSE, 0);

    vbox = gtk_vbox_new(FALSE, 3);
    W.name_label = gtk_label_new(NULL);
    W.title_label = gtk_label_new(NULL);
    W.detail_label = gtk_label_new(NULL);
    gtk_misc_set_alignment(GTK_MISC(W.name_label), 0, .5);
    gtk_misc_set_alignment(GTK_MISC(W.title_label), 0, .5);
    gtk_misc_set_alignment(GTK_MISC(W.detail_label), 0, .5);
    gtk_label_set_ellipsize(GTK_LABEL(W.name_label), PANGO_ELLIPSIZE_END);
    gtk_label_set_ellipsize(GTK_LABEL(W.title_label), PANGO_ELLIPSIZE_END);
    gtk_label_set_ellipsize(GTK_LABEL(W.detail_label), PANGO_ELLIPSIZE_END);
    g_signal_connect(W.detail_label, "activate-link", G_CALLBACK(on_activate_link), NULL);
    gtk_box_pack_start(GTK_BOX(vbox), W.name_label, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(vbox), W.title_label, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(vbox), W.detail_label, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(hbox), vbox, TRUE, TRUE, 0);
    gtk_container_add(GTK_CONTAINER(ebox), hbox);
    g_signal_connect(ebox, "scroll-event", G_CALLBACK(on_header_scroll), NULL);
    return ebox;
}

/* el volumen: el parlante y la barrita (la rueda del mouse también) */
static GtkWidget *
volbox_new(void)
{
    GtkWidget *hbox = gtk_hbox_new(FALSE, 4), *img, *vb;

    img = gtk_image_new_from_icon_name("audio-volume-medium", GTK_ICON_SIZE_MENU);
    W.volume_scale = gtk_hscale_new_with_range(0, 100, 1);
    gtk_scale_set_draw_value(GTK_SCALE(W.volume_scale), FALSE);
    gtk_range_set_increments(GTK_RANGE(W.volume_scale), 5, 10);
    gtk_widget_set_can_focus(W.volume_scale, FALSE);
    gtk_widget_set_size_request(W.volume_scale, 90, -1);
    gtk_widget_set_tooltip_text(W.volume_scale, _("Volume (+ and -, Ctrl+Up and Ctrl+Down)"));
    gtk_box_pack_start(GTK_BOX(hbox), img, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(hbox), W.volume_scale, TRUE, TRUE, 0);
    vb = gtk_vbox_new(FALSE, 0);
    gtk_box_pack_start(GTK_BOX(vb), hbox, FALSE, FALSE, 0);
    return vb;
}

/* grabar: el botón, el tiempo y lo que pesa, y la carpeta */
static GtkWidget *
recbox_new(void)
{
    GtkWidget *hbox = gtk_hbox_new(FALSE, 6), *rec, *folder;

    rec = gtk_toggle_button_new();
    gtk_activatable_set_use_action_appearance(GTK_ACTIVATABLE(rec), FALSE);
    gtk_activatable_set_related_action(GTK_ACTIVATABLE(rec), act("Record"));
    gtk_button_set_use_underline(GTK_BUTTON(rec), TRUE);
    gtk_button_set_label(GTK_BUTTON(rec), _("_Record"));
    gtk_button_set_image(GTK_BUTTON(rec), gtk_image_new_from_stock(GTK_STOCK_MEDIA_RECORD, GTK_ICON_SIZE_BUTTON));
    gtk_widget_set_tooltip_text(rec, _("Record what is playing to a file, as it arrives (Ctrl+R)"));
    folder = gtk_button_new();
    gtk_activatable_set_use_action_appearance(GTK_ACTIVATABLE(folder), FALSE);
    gtk_activatable_set_related_action(GTK_ACTIVATABLE(folder), act("OpenRecordings"));
    gtk_button_set_image(GTK_BUTTON(folder), gtk_image_new_from_stock(GTK_STOCK_DIRECTORY, GTK_ICON_SIZE_BUTTON));
    gtk_widget_set_tooltip_text(folder, _("Open the recordings folder"));
    W.rec_label = gtk_label_new(_("Not recording"));
    gtk_misc_set_alignment(GTK_MISC(W.rec_label), 0, .5);
    gtk_label_set_ellipsize(GTK_LABEL(W.rec_label), PANGO_ELLIPSIZE_MIDDLE);
    gtk_label_set_width_chars(GTK_LABEL(W.rec_label), 18);   /* «● 00:12:34 · 12,3 MB» entero */
    gtk_box_pack_start(GTK_BOX(hbox), rec, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(hbox), W.rec_label, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(hbox), folder, FALSE, FALSE, 0);
    return hbox;
}

static GtkWidget *
take(GtkWidget *w)   /* sacarlo de donde esté, sin destruirlo */
{
    GtkWidget *parent = gtk_widget_get_parent(w);
    if (parent)
        gtk_container_remove(GTK_CONTAINER(parent), w);
    return w;
}

static void
on_paned_moved(GObject *o, GParamSpec *ps, gpointer data)
{
    prefs.paned = gtk_paned_get_position(GTK_PANED(o));
}

/* Arma la disposición elegida con las mismas partes */
static void
apply_layout(void)
{
    GtkWidget *old = W.body, *box;
    GtkWidget *parts[] = { W.header, W.volbox, W.spectrum, W.recbox, W.eqpanel, W.listbox, W.infobar };
    int        i;

    for (i = 0; i < (int)G_N_ELEMENTS(parts); i++) {
        g_object_ref(parts[i]);
        take(parts[i]);
    }
    W.paned = NULL;
    if (prefs.layout == LAYOUT_HORIZONTAL) {
        GtkWidget *left = gtk_vbox_new(FALSE, 6), *right = gtk_vbox_new(FALSE, 0), *row;
        gtk_container_set_border_width(GTK_CONTAINER(left), 6);
        gtk_box_pack_start(GTK_BOX(left), W.header, FALSE, FALSE, 0);
        gtk_widget_set_size_request(W.spectrum, 300, 120);
        gtk_box_pack_start(GTK_BOX(left), W.spectrum, FALSE, FALSE, 0);
        row = gtk_hbox_new(FALSE, 10);
        gtk_box_pack_start(GTK_BOX(row), W.recbox, TRUE, TRUE, 0);
        gtk_box_pack_start(GTK_BOX(row), W.volbox, FALSE, FALSE, 0);
        gtk_box_pack_start(GTK_BOX(left), row, FALSE, FALSE, 0);
        gtk_box_pack_start(GTK_BOX(left), W.eqpanel, FALSE, FALSE, 0);
        gtk_box_pack_start(GTK_BOX(right), W.infobar, FALSE, FALSE, 0);
        gtk_box_pack_start(GTK_BOX(right), W.listbox, TRUE, TRUE, 0);
        box = W.paned = gtk_hpaned_new();
        gtk_paned_pack1(GTK_PANED(box), left, FALSE, FALSE);
        gtk_paned_pack2(GTK_PANED(box), right, TRUE, FALSE);
        gtk_paned_set_position(GTK_PANED(box), prefs.paned);
        g_signal_connect(box, "notify::position", G_CALLBACK(on_paned_moved), NULL);
    } else {
        GtkWidget *top = gtk_hbox_new(FALSE, 6), *inner = gtk_vbox_new(FALSE, 4);
        box = gtk_vbox_new(FALSE, 0);
        gtk_box_pack_start(GTK_BOX(top), W.header, TRUE, TRUE, 0);
        gtk_box_pack_start(GTK_BOX(top), W.volbox, FALSE, FALSE, 8);
        gtk_box_pack_start(GTK_BOX(box), top, FALSE, FALSE, 0);
        gtk_container_set_border_width(GTK_CONTAINER(inner), 4);
        gtk_widget_set_size_request(W.spectrum, 200, 64);
        gtk_box_pack_start(GTK_BOX(inner), W.spectrum, FALSE, FALSE, 0);
        gtk_box_pack_start(GTK_BOX(inner), W.recbox, FALSE, FALSE, 0);
        gtk_box_pack_start(GTK_BOX(inner), W.eqpanel, FALSE, FALSE, 0);
        gtk_box_pack_start(GTK_BOX(box), inner, FALSE, FALSE, 0);
        gtk_box_pack_start(GTK_BOX(box), W.infobar, FALSE, FALSE, 0);
        gtk_box_pack_start(GTK_BOX(box), W.listbox, TRUE, TRUE, 0);
    }
    W.body = box;
    gtk_box_pack_start(GTK_BOX(W.vbox), box, TRUE, TRUE, 0);
    gtk_box_reorder_child(GTK_BOX(W.vbox), box, 2);   /* después del menú y la barra */
    if (old)
        gtk_widget_destroy(old);
    for (i = 0; i < (int)G_N_ELEMENTS(parts); i++)
        g_object_unref(parts[i]);
    gtk_widget_show_all(box);
    gtk_widget_set_visible(W.spectrum, prefs.show_spectrum);
    gtk_widget_set_visible(W.eqpanel, *show_eq_pref());
    gtk_widget_hide(W.infobar);
    W.syncing = TRUE;
    gtk_toggle_action_set_active(GTK_TOGGLE_ACTION(act("ShowEq")), *show_eq_pref());
    W.syncing = FALSE;
    set_logo();
}

/* ---- la ventana ------------------------------------------------------ */

static void
on_drop(GtkWidget *wid, GdkDragContext *ctx, int x, int y, GtkSelectionData *data,
        guint info, guint time, gpointer user)
{
    char   **items = NULL;
    gboolean ok = FALSE;
    int      i, n;

    if (info == 0) {
        items = gtk_selection_data_get_uris(data);
    } else {
        char *text = (char *)gtk_selection_data_get_text(data);
        if (text) {
            g_strdelimit(text, "\r", '\n');
            items = g_strsplit(text, "\n", 2);   /* _NETSCAPE_URL: dirección\ntítulo */
            if (items[0] && items[1]) {
                g_free(items[1]);
                items[1] = NULL;
            }
        }
        g_free(text);
    }
    for (n = 0; items && items[n]; n++)
        ;
    for (i = 0; i < n; i++) {
        if (*g_strstrip(items[i])) {
            bat_open(items[i], i == n - 1);
            ok = TRUE;
        }
    }
    g_strfreev(items);
    gtk_drag_finish(ctx, ok, FALSE, time);
}

static gboolean
on_key_press(GtkWidget *win, GdkEventKey *ev, gpointer data)
{
    GtkWidget *focus = gtk_window_get_focus(GTK_WINDOW(win));
    guint      mods = ev->state & gtk_accelerator_get_default_mod_mask();

    switch (ev->keyval) {   /* las teclas multimedia, con la ventana activa */
    case GDK_KEY_AudioPlay:
    case GDK_KEY_AudioPause:
    case GDK_KEY_AudioStop:  a_play_stop(NULL, NULL); return TRUE;
    case GDK_KEY_AudioNext:  step(+1); return TRUE;
    case GDK_KEY_AudioPrev:  step(-1); return TRUE;
    case GDK_KEY_AudioRaiseVolume: set_volume(prefs.volume + .05); return TRUE;
    case GDK_KEY_AudioLowerVolume: set_volume(prefs.volume - .05); return TRUE;
    case GDK_KEY_AudioMute:
        gtk_toggle_action_set_active(GTK_TOGGLE_ACTION(act("Mute")), !prefs.mute);
        return TRUE;
    }
    if (mods || GTK_IS_EDITABLE(focus))
        return FALSE;
    switch (ev->keyval) {
    case GDK_KEY_space:
        a_play_stop(NULL, NULL);
        return TRUE;
    case GDK_KEY_plus:
    case GDK_KEY_KP_Add:
        set_volume(prefs.volume + .05);
        return TRUE;
    case GDK_KEY_minus:
    case GDK_KEY_KP_Subtract:
        set_volume(prefs.volume - .05);
        return TRUE;
    }
    return FALSE;
}

/* Cerrar la ventana: si hay bandeja, BatRadio sigue ahí (y sonando);
 * si no (WindowMaker sin bandeja, o se la apagó), sale. */
static gboolean
on_delete(GtkWidget *w, GdkEvent *ev, gpointer data)
{
    if (prefs.show_tray && prefs.close_to_tray && tray_embedded())
        bat_window_hide();
    else
        quit();
    return TRUE;
}

void
bat_window_new(void)
{
    static const GtkTargetEntry drop[] = {
        { "text/uri-list", 0, 0 }, { "_NETSCAPE_URL", 0, 1 },
        { "text/plain;charset=utf-8", 0, 1 }, { "UTF8_STRING", 0, 1 }, { "text/plain", 0, 1 },
    };
    GtkWidget   *vbox, *frame, *status, *ca;
    GError      *err = NULL;
    GtkTreeIter  it;
    int          i;

    W.player = player_new(on_player, NULL);
    logos_init(on_logo_ready, NULL);
    W.store = stations_load();

    W.win = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    if (prefs.layout == LAYOUT_HORIZONTAL)
        gtk_window_set_default_size(GTK_WINDOW(W.win), prefs.width, prefs.height);
    else
        gtk_window_set_default_size(GTK_WINDOW(W.win), prefs.vwidth, prefs.vheight);
    gtk_window_set_icon_name(GTK_WINDOW(W.win), BAT_APP);
    gtk_window_set_role(GTK_WINDOW(W.win), "radio");
    gtk_window_set_title(GTK_WINDOW(W.win), BAT_NAME);

    W.ag = gtk_action_group_new("bat");
    gtk_action_group_set_translation_domain(W.ag, GETTEXT_PACKAGE);
    gtk_action_group_add_actions(W.ag, entries, G_N_ELEMENTS(entries), NULL);
    gtk_action_group_add_toggle_actions(W.ag, toggles, G_N_ELEMENTS(toggles), NULL);
    gtk_action_group_add_radio_actions(W.ag, layouts, G_N_ELEMENTS(layouts), prefs.layout,
                                       G_CALLBACK(a_layout), NULL);
    /* en la barra normal el nombre va abajo del ícono: corto */
    g_object_set(act("Prev"), "short-label", _("Previous"), NULL);
    g_object_set(act("Next"), "short-label", _("Next"), NULL);
    g_object_set(act("AddUrl"), "short-label", _("Add"), NULL);
    g_object_set(act("Browse"), "short-label", _("Search"), NULL);
    g_object_set(act("Open"), "short-label", _("Import"), NULL);
    g_object_set(act("Export"), "short-label", _("Export"), NULL);
    g_object_set(act("Remove"), "short-label", _("Remove"), NULL);
    g_object_set(act("CopyTitle"), "short-label", _("Copy Title"), NULL);
    g_object_set(act("Mute"), "short-label", _("Mute"), "icon-name", "audio-volume-high", NULL);
    g_object_set(act("Record"), "short-label", _("Record"), NULL);

    W.ui = gtk_ui_manager_new();
    gtk_ui_manager_insert_action_group(W.ui, W.ag, 0);
    if (!gtk_ui_manager_add_ui_from_string(W.ui, ui_xml, -1, &err)) {
        g_warning("UI: %s", err->message);
        g_error_free(err);
    }
    gtk_window_add_accel_group(GTK_WINDOW(W.win), gtk_ui_manager_get_accel_group(W.ui));
    W.menubar = gtk_ui_manager_get_widget(W.ui, "/Menu");
    W.toolbar = gtk_ui_manager_get_widget(W.ui, "/Toolbar");

    for (i = 0; compact_only[i]; i++) {
        char      *path = g_strconcat("/Toolbar/", compact_only[i], NULL);
        GtkWidget *w = gtk_ui_manager_get_widget(W.ui, path);
        if (w)
            tbstyle_compact_only(GTK_TOOL_ITEM(w));
        g_free(path);
    }
    tbstyle_add(W.toolbar);   /* normal o compacta (Ctrl+Alt+H) */
    tbstyle_watch(act("ToolbarCompact"));

    /* los avisos (falta un plugin, no se pudo conectar…) */
    W.infobar = gtk_info_bar_new_with_buttons(GTK_STOCK_CLOSE, GTK_RESPONSE_CLOSE, NULL);
    W.info_label = gtk_label_new(NULL);
    gtk_label_set_line_wrap(GTK_LABEL(W.info_label), TRUE);
    gtk_widget_set_size_request(W.info_label, 320, -1);   /* que no ensanche la ventana */
    gtk_label_set_selectable(GTK_LABEL(W.info_label), TRUE);
    gtk_misc_set_alignment(GTK_MISC(W.info_label), 0, .5);
    ca = gtk_info_bar_get_content_area(GTK_INFO_BAR(W.infobar));
    gtk_box_pack_start(GTK_BOX(ca), W.info_label, TRUE, TRUE, 0);
    g_signal_connect(W.infobar, "response", G_CALLBACK(gtk_widget_hide), NULL);

    /* barra de estado: estado | formato | volumen */
    status = gtk_hbox_new(FALSE, 8);
    gtk_container_set_border_width(GTK_CONTAINER(status), 2);
    W.state_label = gtk_label_new("");
    W.format_label = gtk_label_new("");
    W.volume_label = gtk_label_new("");
    gtk_misc_set_alignment(GTK_MISC(W.state_label), 0, .5);
    gtk_widget_set_tooltip_text(W.format_label, _("Format and quality of the sound"));
    gtk_box_pack_start(GTK_BOX(status), W.state_label, TRUE, TRUE, 4);
    gtk_box_pack_start(GTK_BOX(status), W.format_label, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(status), gtk_vseparator_new(), FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(status), W.volume_label, FALSE, FALSE, 4);
    frame = gtk_frame_new(NULL);
    gtk_frame_set_shadow_type(GTK_FRAME(frame), GTK_SHADOW_IN);
    gtk_container_add(GTK_CONTAINER(frame), status);

    /* las partes, que cada disposición acomoda a su manera */
    W.header = header_new();
    W.volbox = volbox_new();
    W.spectrum = spectrum_new();
    W.recbox = recbox_new();
    W.eqpanel = eq_panel_new(W.player);
    W.listbox = list_new();

    vbox = W.vbox = gtk_vbox_new(FALSE, 0);
    gtk_box_pack_start(GTK_BOX(vbox), W.menubar, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(vbox), W.toolbar, FALSE, FALSE, 0);
    gtk_box_pack_end(GTK_BOX(vbox), frame, FALSE, FALSE, 0);
    gtk_container_add(GTK_CONTAINER(W.win), vbox);
    apply_layout();

    gtk_drag_dest_set(W.win, GTK_DEST_DEFAULT_ALL, drop, G_N_ELEMENTS(drop),
                      GDK_ACTION_COPY | GDK_ACTION_LINK);
    g_signal_connect(W.win, "drag-data-received", G_CALLBACK(on_drop), NULL);
    g_signal_connect(W.win, "key-press-event", G_CALLBACK(on_key_press), NULL);
    g_signal_connect(W.win, "delete-event", G_CALLBACK(on_delete), NULL);

    /* el volumen y el silencio de la última vez */
    g_signal_connect(W.volume_scale, "value-changed", G_CALLBACK(on_volume), NULL);
    gtk_range_set_value(GTK_RANGE(W.volume_scale), prefs.volume * 100);
    on_volume(GTK_RANGE(W.volume_scale), NULL);
    gtk_toggle_action_set_active(GTK_TOGGLE_ACTION(act("Mute")), prefs.mute);
    player_set_mute(W.player, prefs.mute);

    gtk_widget_show_all(vbox);
    gtk_widget_hide(W.infobar);
    /* Ver: las barritas y el ecualizador, como quedaron */
    gtk_toggle_action_set_active(GTK_TOGGLE_ACTION(act("ShowSpectrum")), prefs.show_spectrum);
    a_show_spectrum(GTK_TOGGLE_ACTION(act("ShowSpectrum")), NULL);
    gtk_widget_set_visible(W.eqpanel, *show_eq_pref());

    /* la última radio, elegida y lista para sonar (con Espacio) */
    if (stations_find(W.store, prefs.last_uri, &it)) {
        set_current(&it);
        select_iter(&it);
        player_open(W.player, prefs.last_uri);
    }
    /* los íconos que falten, de a uno, de fondo */
    {
        gboolean valid = gtk_tree_model_get_iter_first(GTK_TREE_MODEL(W.store), &it);
        while (valid) {
            want_logo(&it, FALSE);
            valid = gtk_tree_model_iter_next(GTK_TREE_MODEL(W.store), &it);
        }
    }
    /* la bandeja */
    gtk_toggle_action_set_active(GTK_TOGGLE_ACTION(act("ShowTray")), prefs.show_tray);
    gtk_toggle_action_set_active(GTK_TOGGLE_ACTION(act("CloseToTray")), prefs.close_to_tray);
    gtk_action_set_sensitive(act("CloseToTray"), prefs.show_tray);
    tray_init();
    if (prefs.show_tray)
        tray_set_visible(TRUE);

    update_all();
    gtk_widget_grab_focus(W.list);
    if (H.start_hidden && prefs.show_tray) {
        gtk_widget_realize(W.win);
        g_timeout_add_seconds(3, show_if_no_tray, NULL);
    } else {
        gtk_widget_show(W.win);
    }
}
