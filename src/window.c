/* window.c - la ventana: lo que suena arriba, la lista de radios abajo
 *
 * Copyright (C) 2026 Santiago Roland Alvarez (@asterismo)
 * Licencia: GNU GPL v3 o posterior. Ver COPYING.
 *
 * Como Goodvibes, pero en GTK2: arriba la radio que suena y el tema, en
 * el medio la lista de radios (doble clic o Enter para escuchar) y abajo
 * la barra de estado. El menú, la barra de herramientas normal o
 * compacta (Ctrl+Alt+H) y F1 son los de toda la familia.
 */
#include <string.h>
#include "batradio.h"
#include "tbstyle.h"

typedef struct {
    GtkWidget           *win, *menubar, *toolbar, *list;
    GtkWidget           *logo, *name_label, *title_label, *detail_label;
    GtkWidget           *infobar, *info_label;
    GtkWidget           *state_label, *format_label, *volume_label;
    GtkWidget           *volume_scale;
    GtkActionGroup      *ag;
    GtkUIManager        *ui;
    GtkListStore        *store;
    GtkTreeRowReference *current;   /* la radio que tiene el reproductor */
    Player              *player;
    gboolean             syncing;
} BatWin;

static BatWin W;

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

static void
select_iter(GtkTreeIter *it)
{
    GtkTreePath *path = gtk_tree_model_get_path(GTK_TREE_MODEL(W.store), it);

    gtk_tree_view_set_cursor(GTK_TREE_VIEW(W.list), path, NULL, FALSE);
    gtk_tree_path_free(path);
    g_idle_add_full(G_PRIORITY_LOW, scroll_to_cursor, NULL, NULL);
}

static gboolean
selected_iter(GtkTreeIter *it)
{
    return gtk_tree_selection_get_selected(gtk_tree_view_get_selection(GTK_TREE_VIEW(W.list)),
                                           NULL, it);
}

static void
play_iter(GtkTreeIter *it)
{
    char *uri;

    gtk_tree_model_get(GTK_TREE_MODEL(W.store), it, ST_URI, &uri, -1);
    set_current(it);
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

static void
set_logo(void)
{
    GtkIconTheme *t = gtk_icon_theme_get_default();
    const char   *names[] = { BAT_APP, "audio-x-generic", NULL };
    int           i;

    for (i = 0; names[i]; i++)
        if (gtk_icon_theme_has_icon(t, names[i])) {
            gtk_image_set_from_icon_name(GTK_IMAGE(W.logo), names[i], GTK_ICON_SIZE_DIALOG);
            gtk_image_set_pixel_size(GTK_IMAGE(W.logo), 48);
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
    gtk_label_set_text(GTK_LABEL(W.state_label), state);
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
        gtk_action_set_sensitive(act("Reconnect"), have);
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
    } else if (st == PS_PLAYING || st == PS_STOPPED) {
        show_info(GTK_MESSAGE_INFO, NULL);
    }

    /* el título de la ventana */
    if (name) {
        t = g_strdup_printf("%s — %s", name, BAT_NAME);
        gtk_window_set_title(GTK_WINDOW(W.win), t);
        g_free(t);
    } else {
        gtk_window_set_title(GTK_WINDOW(W.win), BAT_NAME);
    }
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
add_station(const char *uri, const char *name, const char *genre, gboolean play)
{
    GtkTreeIter it;

    if (!stations_find(W.store, uri, &it)) {
        char *host = NULL;
        if (!name || !*name)
            host = uri_host(uri);
        stations_append(W.store, &it, host ? host : name, genre, uri, host != NULL);
        g_free(host);
        stations_save(W.store);
    }
    if (play) {
        play_iter(&it);
    } else {
        select_iter(&it);
    }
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
                char *host = e->title ? NULL : uri_host(e->uri);
                stations_append(W.store, &it, e->title ? e->title : host, e->genre, e->uri, host != NULL);
                g_free(host);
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
        add_station(e->uri, pl->title ? pl->title : e->title ? e->title : base, e->genre, play);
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

static void
step(int dir)
{
    GtkTreeIter  it;
    GtkTreePath *path;
    int          n = gtk_tree_model_iter_n_children(GTK_TREE_MODEL(W.store), NULL), i;

    if (!n)
        return;
    if (!current_iter(&it) && !selected_iter(&it)) {
        i = dir > 0 ? 0 : n - 1;
    } else {
        path = gtk_tree_model_get_path(GTK_TREE_MODEL(W.store), &it);
        i = (gtk_tree_path_get_indices(path)[0] + dir + n) % n;
        gtk_tree_path_free(path);
    }
    if (gtk_tree_model_iter_nth_child(GTK_TREE_MODEL(W.store), &it, NULL, i))
        play_iter(&it);
}

static void a_prev(GtkAction *a, gpointer d) { step(-1); }
static void a_next(GtkAction *a, gpointer d) { step(+1); }

static void
a_reconnect(GtkAction *a, gpointer data)
{
    GtkTreeIter it;

    if (current_iter(&it))
        play_iter(&it);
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
a_open(GtkAction *a, gpointer data)
{
    GtkWidget     *d;
    GtkFileFilter *f;
    GSList        *files, *l;

    d = gtk_file_chooser_dialog_new(_("Open a List of Stations"), GTK_WINDOW(W.win),
                                    GTK_FILE_CHOOSER_ACTION_OPEN,
                                    GTK_STOCK_CANCEL, GTK_RESPONSE_CANCEL,
                                    GTK_STOCK_OPEN, GTK_RESPONSE_ACCEPT, NULL);
    gtk_file_chooser_set_select_multiple(GTK_FILE_CHOOSER(d), TRUE);
    if (prefs.last_dir)
        gtk_file_chooser_set_current_folder(GTK_FILE_CHOOSER(d), prefs.last_dir);
    f = gtk_file_filter_new();
    gtk_file_filter_set_name(f, _("Station lists (.m3u, .pls, .xspf)"));
    gtk_file_filter_add_pattern(f, "*.[mM]3[uU]");
    gtk_file_filter_add_pattern(f, "*.[mM]3[uU]8");
    gtk_file_filter_add_pattern(f, "*.[pP][lL][sS]");
    gtk_file_filter_add_pattern(f, "*.[xX][sS][pP][fF]");
    gtk_file_chooser_add_filter(GTK_FILE_CHOOSER(d), f);
    f = gtk_file_filter_new();
    gtk_file_filter_set_name(f, _("All files"));
    gtk_file_filter_add_pattern(f, "*");
    gtk_file_chooser_add_filter(GTK_FILE_CHOOSER(d), f);

    if (gtk_dialog_run(GTK_DIALOG(d)) == GTK_RESPONSE_ACCEPT) {
        g_free(prefs.last_dir);
        prefs.last_dir = gtk_file_chooser_get_current_folder(GTK_FILE_CHOOSER(d));
        files = gtk_file_chooser_get_filenames(GTK_FILE_CHOOSER(d));
        gtk_widget_destroy(d);
        for (l = files; l; l = l->next)
            bat_open(l->data, l->next == NULL);
        g_slist_free_full(files, g_free);
        return;
    }
    gtk_widget_destroy(d);
}

static void
quit(void)
{
    if (!(gdk_window_get_state(gtk_widget_get_window(W.win)) &
          (GDK_WINDOW_STATE_MAXIMIZED | GDK_WINDOW_STATE_FULLSCREEN)))
        gtk_window_get_size(GTK_WINDOW(W.win), &prefs.width, &prefs.height);
    prefs_save();
    player_stop(W.player);
    gtk_main_quit();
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

static const GtkActionEntry entries[] = {
    { "RadioMenu", NULL, N_("_Radio"), NULL, NULL, NULL },
    { "PlayMenu",  NULL, N_("_Playback"), NULL, NULL, NULL },
    { "ViewMenu",  NULL, N_("_View"), NULL, NULL, NULL },
    { "HelpMenu",  NULL, N_("_Help"), NULL, NULL, NULL },

    { "AddUrl",  GTK_STOCK_ADD,    N_("_Add a Station…"), "<control>L", N_("Add a station by its address and listen to it"), G_CALLBACK(a_add_url) },
    { "Open",    GTK_STOCK_OPEN,   N_("_Open…"), "<control>O", N_("Add the stations of a .m3u, .pls or .xspf file"), G_CALLBACK(a_open) },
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

    { "Shortcuts", NULL,            N_("_Keyboard Shortcuts"), "F1", NULL, G_CALLBACK(a_shortcuts) },
    { "About",     GTK_STOCK_ABOUT, N_("_About"), NULL, NULL, G_CALLBACK(a_about) },
};

static const GtkToggleActionEntry toggles[] = {
    { "Mute", NULL, N_("_Mute"), "<control>M", N_("No sound (the radio keeps playing)"), G_CALLBACK(a_mute), FALSE },
    { "ToolbarCompact", NULL, N_("_Compact Toolbar"), TBSTYLE_ACCEL, N_("Only small icons in the toolbar, without the names"), NULL, FALSE },
};

/* los que van solo en la barra compacta */
static const char *compact_only[] = { "SepC", "Remove", "CopyTitle", "Reconnect", NULL };

static const char *ui_xml =
"<ui>"
" <menubar name='Menu'>"
"  <menu action='RadioMenu'>"
"   <menuitem action='AddUrl'/><menuitem action='Open'/>"
"   <separator/><menuitem action='CopyUri'/><menuitem action='Remove'/>"
"   <separator/><menuitem action='Quit'/>"
"  </menu>"
"  <menu action='PlayMenu'>"
"   <menuitem action='PlayStop'/><menuitem action='Reconnect'/>"
"   <separator/><menuitem action='Prev'/><menuitem action='Next'/>"
"   <separator/><menuitem action='VolUp'/><menuitem action='VolDown'/><menuitem action='Mute'/>"
"   <separator/><menuitem action='CopyTitle'/>"
"  </menu>"
"  <menu action='ViewMenu'><menuitem action='ToolbarCompact'/></menu>"
"  <menu action='HelpMenu'><menuitem action='Shortcuts'/><menuitem action='About'/></menu>"
" </menubar>"
" <toolbar name='Toolbar'>"
"  <toolitem action='Prev'/><toolitem action='PlayStop'/><toolitem action='Next'/>"
"  <separator/><toolitem action='AddUrl'/><toolitem action='Open'/>"
"  <separator name='SepC'/><toolitem action='Remove'/><toolitem action='CopyTitle'/>"
"  <toolitem action='Reconnect'/>"
"  <toolitem action='Mute'/>"
" </toolbar>"
" <popup name='ListMenu'>"
"  <menuitem action='PlayStop'/><separator/><menuitem action='CopyUri'/><menuitem action='Remove'/>"
" </popup>"
"</ui>";

/* ---- la lista ------------------------------------------------------ */

static void
on_row_activated(GtkTreeView *tv, GtkTreePath *path, GtkTreeViewColumn *c, gpointer data)
{
    GtkTreeIter it;

    if (gtk_tree_model_get_iter(GTK_TREE_MODEL(W.store), &it, path))
        play_iter(&it);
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
    GtkWidget         *scroll;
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

    scroll = gtk_scrolled_window_new(NULL, NULL);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_shadow_type(GTK_SCROLLED_WINDOW(scroll), GTK_SHADOW_IN);
    gtk_container_add(GTK_CONTAINER(scroll), W.list);
    return scroll;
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
    gtk_container_set_border_width(GTK_CONTAINER(hbox), 10);
    W.logo = gtk_image_new();
    gtk_misc_set_alignment(GTK_MISC(W.logo), .5, 0);
    set_logo();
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

    /* el volumen, a la derecha (la rueda del mouse sobre todo este
     * recuadro también lo cambia) */
    W.volume_scale = gtk_hscale_new_with_range(0, 100, 1);
    gtk_scale_set_draw_value(GTK_SCALE(W.volume_scale), FALSE);
    gtk_range_set_increments(GTK_RANGE(W.volume_scale), 5, 10);
    gtk_widget_set_can_focus(W.volume_scale, FALSE);
    gtk_widget_set_size_request(W.volume_scale, 100, -1);
    gtk_widget_set_tooltip_text(W.volume_scale, _("Volume (+ and -, Ctrl+Up and Ctrl+Down)"));
    vbox = gtk_vbox_new(FALSE, 0);
    gtk_box_pack_start(GTK_BOX(vbox), W.volume_scale, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(hbox), vbox, FALSE, FALSE, 0);
    gtk_container_add(GTK_CONTAINER(ebox), hbox);
    g_signal_connect(ebox, "scroll-event", G_CALLBACK(on_header_scroll), NULL);
    return ebox;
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

static gboolean
on_delete(GtkWidget *w, GdkEvent *ev, gpointer data)
{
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
    W.store = stations_load();

    W.win = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_window_set_default_size(GTK_WINDOW(W.win), prefs.width, prefs.height);
    gtk_window_set_icon_name(GTK_WINDOW(W.win), BAT_APP);
    gtk_window_set_role(GTK_WINDOW(W.win), "radio");
    gtk_window_set_title(GTK_WINDOW(W.win), BAT_NAME);

    W.ag = gtk_action_group_new("bat");
    gtk_action_group_set_translation_domain(W.ag, GETTEXT_PACKAGE);
    gtk_action_group_add_actions(W.ag, entries, G_N_ELEMENTS(entries), NULL);
    gtk_action_group_add_toggle_actions(W.ag, toggles, G_N_ELEMENTS(toggles), NULL);
    /* en la barra normal el nombre va abajo del ícono: corto */
    g_object_set(act("Prev"), "short-label", _("Previous"), NULL);
    g_object_set(act("Next"), "short-label", _("Next"), NULL);
    g_object_set(act("AddUrl"), "short-label", _("Add"), NULL);
    g_object_set(act("Open"), "short-label", _("Open"), NULL);
    g_object_set(act("Remove"), "short-label", _("Remove"), NULL);
    g_object_set(act("CopyTitle"), "short-label", _("Copy Title"), NULL);
    g_object_set(act("Mute"), "short-label", _("Mute"), "icon-name", "audio-volume-high", NULL);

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

    vbox = gtk_vbox_new(FALSE, 0);
    gtk_box_pack_start(GTK_BOX(vbox), W.menubar, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(vbox), W.toolbar, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(vbox), header_new(), FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(vbox), W.infobar, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(vbox), list_new(), TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(vbox), frame, FALSE, FALSE, 0);
    gtk_container_add(GTK_CONTAINER(W.win), vbox);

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

    /* la última radio, elegida y lista para sonar (con Espacio) */
    if (stations_find(W.store, prefs.last_uri, &it)) {
        set_current(&it);
        select_iter(&it);
        player_open(W.player, prefs.last_uri);
    }
    update_all();
    gtk_widget_show(W.win);
    gtk_widget_grab_focus(W.list);
}
