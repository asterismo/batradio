/* stations.c - la lista de radios (~/.config/batradio/radios.m3u)
 *
 * Copyright (C) 2026 Santiago Roland Alvarez (@asterismo)
 * Licencia: GNU GPL v3 o posterior. Ver COPYING.
 *
 * Se guarda como una .m3u común (se puede abrir con cualquier otro
 * reproductor), con el estilo en group-title, el ícono en tvg-logo (como
 * las listas de IPTV) y la página de la radio en homepage:
 *     #EXTINF:-1 homepage="https://www.radioswissjazz.ch" group-title="Jazz",Radio Swiss Jazz
 *     https://stream.srg-ssr.ch/m/rsj/mp3_128
 * La primera vez se arranca con las radios de ejemplo de
 * PKGDATADIR/radios.m3u (o data/radios.m3u, sin instalar).
 */
#include <string.h>
#include "batradio.h"

void
stations_append(GtkListStore *store, GtkTreeIter *it, const char *name, const char *genre,
                const char *uri, gboolean autoname)
{
    GtkTreeIter tmp;

    if (!it)
        it = &tmp;
    GdkPixbuf  *logo = logos_get(uri, 24);

    gtk_list_store_insert_with_values(store, it, -1, ST_ICON, NULL, ST_NAME, name,
                                      ST_GENRE, genre ? genre : "", ST_URI, uri,
                                      ST_AUTO, autoname, ST_LOGO, logo, -1);
    if (logo)
        g_object_unref(logo);
}

void
stations_append_entry(GtkListStore *store, GtkTreeIter *it, PlEntry *e)
{
    GtkTreeIter tmp;
    char       *host = NULL;

    if (!it)
        it = &tmp;
    if (!e->title)
        host = uri_host(e->uri);
    stations_append(store, it, e->title ? e->title : host, e->genre, e->uri, e->title == NULL);
    gtk_list_store_set(store, it, ST_LOGO_URL, e->logo, ST_HOMEPAGE, e->homepage, -1);
    g_free(host);
}

static void
fill(GtkListStore *store, Playlist *pl)
{
    guint i;

    for (i = 0; pl && i < pl->entries->len; i++)
        stations_append_entry(store, NULL, g_ptr_array_index(pl->entries, i));
}

GtkListStore *
stations_load(void)
{
    GtkListStore *store = gtk_list_store_new(ST_N, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING,
                                             G_TYPE_STRING, G_TYPE_BOOLEAN, GDK_TYPE_PIXBUF,
                                             G_TYPE_STRING, G_TYPE_STRING);
    char         *path = prefs_path("radios.m3u");
    /* sin instalar (./batradio desde el código), las de data/ */
    char         *defs = g_file_test("data/radios.m3u", G_FILE_TEST_EXISTS) &&
                         !g_file_test(PKGDATADIR "/radios.m3u", G_FILE_TEST_EXISTS)
                         ? g_strdup("data/radios.m3u") : g_strdup(PKGDATADIR "/radios.m3u");
    Playlist     *pl, *dl;
    gboolean      own = g_file_test(path, G_FILE_TEST_EXISTS);

    pl = playlist_load_file(own ? path : defs, NULL);
    fill(store, pl);
    playlist_free(pl);
    /* la lista propia, de una versión anterior: a las radios de ejemplo que
     * tiene les faltan la página y el ícono; se completan */
    if (own && (dl = playlist_load_file(defs, NULL))) {
        guint       i;
        GtkTreeIter it;
        for (i = 0; i < dl->entries->len; i++) {
            PlEntry *e = g_ptr_array_index(dl->entries, i);
            char    *home = NULL, *logo = NULL;
            if (!stations_find(store, e->uri, &it))
                continue;
            gtk_tree_model_get(GTK_TREE_MODEL(store), &it, ST_HOMEPAGE, &home, ST_LOGO_URL, &logo, -1);
            if ((!home || !*home) && e->homepage)
                gtk_list_store_set(store, &it, ST_HOMEPAGE, e->homepage, -1);
            if ((!logo || !*logo) && e->logo)
                gtk_list_store_set(store, &it, ST_LOGO_URL, e->logo, -1);
            g_free(home);
            g_free(logo);
        }
        playlist_free(dl);
    }
    g_free(defs);
    g_free(path);
    return store;
}

/* el nombre y el estilo, sin lo que rompería la línea #EXTINF */
static char *
clean(const char *s, gboolean in_quotes)
{
    char *r = g_strdup(s ? s : "");
    g_strdelimit(r, "\r\n", ' ');
    if (in_quotes)
        g_strdelimit(r, "\"", '\'');
    return r;
}

gboolean
stations_save(GtkListStore *store)
{
    GString    *out = g_string_new("#EXTM3U\n");
    GtkTreeIter it;
    gboolean    ok, valid;
    char       *path = prefs_path("radios.m3u"), *dir = g_path_get_dirname(path);
    GError     *err = NULL;

    valid = gtk_tree_model_get_iter_first(GTK_TREE_MODEL(store), &it);
    while (valid) {
        char *name, *genre, *uri, *logo, *home, *n, *g;
        gtk_tree_model_get(GTK_TREE_MODEL(store), &it, ST_NAME, &name, ST_GENRE, &genre,
                           ST_URI, &uri, ST_LOGO_URL, &logo, ST_HOMEPAGE, &home, -1);
        n = clean(name, FALSE);
        g_string_append(out, "#EXTINF:-1");
        if (logo && *logo) {
            g = clean(logo, TRUE);
            g_string_append_printf(out, " tvg-logo=\"%s\"", g);
            g_free(g);
        }
        if (home && *home) {
            g = clean(home, TRUE);
            g_string_append_printf(out, " homepage=\"%s\"", g);
            g_free(g);
        }
        g = clean(genre, TRUE);
        if (*g)
            g_string_append_printf(out, " group-title=\"%s\"", g);
        g_string_append_printf(out, ",%s\n%s\n", n, uri);
        g_free(n);
        g_free(g);
        g_free(logo);
        g_free(home);
        g_free(name);
        g_free(genre);
        g_free(uri);
        valid = gtk_tree_model_iter_next(GTK_TREE_MODEL(store), &it);
    }
    g_mkdir_with_parents(dir, 0700);
    ok = g_file_set_contents(path, out->str, out->len, &err);
    if (!ok) {
        g_warning("%s: %s", path, err->message);
        g_error_free(err);
    }
    g_string_free(out, TRUE);
    g_free(dir);
    g_free(path);
    return ok;
}

gboolean
stations_find(GtkListStore *store, const char *uri, GtkTreeIter *it)
{
    gboolean valid = gtk_tree_model_get_iter_first(GTK_TREE_MODEL(store), it);

    while (valid && uri) {
        char    *u;
        gboolean same;
        gtk_tree_model_get(GTK_TREE_MODEL(store), it, ST_URI, &u, -1);
        same = g_strcmp0(u, uri) == 0;
        g_free(u);
        if (same)
            return TRUE;
        valid = gtk_tree_model_iter_next(GTK_TREE_MODEL(store), it);
    }
    return FALSE;
}
