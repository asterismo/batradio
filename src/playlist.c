/* playlist.c - listas de reproducción: .m3u (y .m3u8), .pls y .xspf
 *
 * Copyright (C) 2026 Santiago Roland Alvarez (@asterismo)
 * Licencia: GNU GPL v3 o posterior. Ver COPYING.
 *
 * GStreamer no lee estas listas (salvo los .m3u8 de HLS): las radios las
 * dan para que el programa saque de ahí la dirección del sonido, muchas
 * veces con varios servidores de repuesto (File1, File2…).
 */
#include <string.h>
#include "batradio.h"

gboolean
uri_is_remote(const char *s)
{
    return s && (g_ascii_strncasecmp(s, "http://", 7) == 0 ||
                 g_ascii_strncasecmp(s, "https://", 8) == 0);
}

char *
uri_host(const char *uri)
{
    const char *p = strstr(uri, "://"), *e;

    if (!p)
        return g_path_get_basename(uri);
    p += 3;
    e = p + strcspn(p, ":/?#");
    return g_strndup(p, e - p);
}

/* sin la consulta (?…) ni el fragmento (#…), en minúsculas */
static char *
bare_name(const char *name)
{
    char *s = g_ascii_strdown(name, -1);
    if (uri_is_remote(s))
        s[strcspn(s, "?#")] = '\0';
    return s;
}

PlKind
playlist_kind_from_name(const char *name)
{
    char  *s;
    PlKind k = PL_NONE;

    if (!name)
        return PL_NONE;
    s = bare_name(name);
    if (g_str_has_suffix(s, ".m3u") || g_str_has_suffix(s, ".m3u8"))
        k = PL_M3U;
    else if (g_str_has_suffix(s, ".pls"))
        k = PL_PLS;
    else if (g_str_has_suffix(s, ".xspf"))
        k = PL_XSPF;
    g_free(s);
    return k;
}

/* ¿Es una lista? Por el tipo que dice el servidor o por cómo empieza. */
PlKind
playlist_sniff(const char *data, gsize len, const char *ctype)
{
    gsize i, n = MIN(len, 1024);
    char *head;

    if (ctype) {
        if (g_str_has_prefix(ctype, "audio/x-scpls"))
            return PL_PLS;
        if (g_str_has_prefix(ctype, "audio/x-mpegurl") || g_str_has_prefix(ctype, "audio/mpegurl") ||
            g_str_has_prefix(ctype, "application/x-mpegurl") ||
            g_str_has_prefix(ctype, "application/vnd.apple.mpegurl"))
            return PL_M3U;
        if (g_str_has_prefix(ctype, "application/xspf+xml"))
            return PL_XSPF;
    }
    if (!data || !len)
        return PL_NONE;
    for (i = 0; i < n; i++)            /* sonido, no texto */
        if (data[i] == '\0')
            return PL_NONE;
    i = 0;
    if (n >= 3 && (guchar)data[0] == 0xEF && (guchar)data[1] == 0xBB && (guchar)data[2] == 0xBF)
        i = 3;                         /* BOM de UTF-8 */
    while (i < n && g_ascii_isspace(data[i]))
        i++;
    head = g_ascii_strdown(data + i, n - i);
    if (g_str_has_prefix(head, "[playlist]")) {
        g_free(head);
        return PL_PLS;
    }
    if (g_str_has_prefix(head, "#extm3u")) {
        g_free(head);
        return PL_M3U;
    }
    if ((g_str_has_prefix(head, "<?xml") || g_str_has_prefix(head, "<playlist")) &&
        strstr(head, "xspf")) {
        g_free(head);
        return PL_XSPF;
    }
    /* una lista suelta de direcciones, sin encabezado */
    if (g_str_has_prefix(head, "http://") || g_str_has_prefix(head, "https://")) {
        g_free(head);
        return PL_M3U;
    }
    g_free(head);
    return PL_NONE;
}

/* Un texto que puede no venir en UTF-8 (las .pls viejas, en Latin-1) */
static char *
utf8(const char *s, gssize len)
{
    char *r;

    if (len < 0)
        len = strlen(s);
    if (g_utf8_validate(s, len, NULL))
        r = g_strndup(s, len);
    else
        r = g_convert(s, len, "UTF-8", "ISO-8859-1", NULL, NULL, NULL);
    if (r)
        g_strstrip(r);
    if (r && !*r) {
        g_free(r);
        r = NULL;
    }
    return r;
}

char *
playlist_resolve(const char *ref, const char *base)
{
    char *dir, *r, *scheme;

    if (!ref || !*ref)
        return NULL;
    scheme = g_uri_parse_scheme(ref);
    if (scheme) {
        g_free(scheme);
        return g_strdup(ref);
    }
    if (!base)
        return g_strdup(ref);
    if (uri_is_remote(base)) {
        const char *host = strstr(base, "://") + 3;
        const char *path = strchr(host, '/');
        gsize       root = path ? (gsize)(path - base) : strlen(base);
        if (ref[0] == '/') {
            dir = g_strndup(base, root);
            r = g_strconcat(dir, ref, NULL);
            g_free(dir);
            return r;
        }
        dir = g_strndup(base, strcspn(base, "?#"));
        if (path && strrchr(dir, '/') >= dir + root)
            *(strrchr(dir, '/') + 1) = '\0';
        else {
            char *t = g_strconcat(dir, "/", NULL);
            g_free(dir);
            dir = t;
        }
        r = g_strconcat(dir, ref, NULL);
        g_free(dir);
        return r;
    }
    /* un archivo local: relativo a su carpeta */
    if (g_path_is_absolute(ref))
        return g_filename_to_uri(ref, NULL, NULL);
    dir = g_path_get_dirname(base);
    {
        char *path = g_build_filename(dir, ref, NULL);
        r = g_filename_to_uri(path, NULL, NULL);
        g_free(path);
    }
    g_free(dir);
    return r;
}

static void
entry_free(gpointer e)
{
    PlEntry *pe = e;
    g_free(pe->uri);
    g_free(pe->title);
    g_free(pe->genre);
    g_free(pe->logo);
    g_free(pe->homepage);
    g_free(pe);
}

static Playlist *
playlist_new(void)
{
    Playlist *pl = g_new0(Playlist, 1);
    pl->entries = g_ptr_array_new_with_free_func(entry_free);
    return pl;
}

void
playlist_free(Playlist *pl)
{
    if (!pl)
        return;
    g_ptr_array_unref(pl->entries);
    g_free(pl->title);
    g_free(pl);
}

static PlEntry *
add(Playlist *pl, const char *ref, const char *base, char *title, char *genre)
{
    char *uri = playlist_resolve(ref, base);
    if (uri) {
        PlEntry *e = g_new0(PlEntry, 1);
        e->uri = uri;
        e->title = title;
        e->genre = genre;
        g_ptr_array_add(pl->entries, e);
        return e;
    }
    g_free(title);
    g_free(genre);
    return NULL;
}

/* ---- .m3u ------------------------------------------------------------- */

/* #EXTINF:-1 group-title="Jazz" tvg-logo="…",Nombre de la radio */
/* el valor de NOMBRE="…" antes de la coma del título, o NULL */
static char *
extinf_attr(const char *s, const char *end, const char *name)
{
    char       *pat = g_strconcat(name, "=\"", NULL);
    const char *g = strstr(s, pat);
    char       *r = NULL;

    if (g && g < end) {
        g += strlen(pat);
        r = utf8(g, strcspn(g, "\""));
    }
    g_free(pat);
    return r;
}

static void
parse_extinf(const char *s, char **title, char **genre, char **logo, char **homepage)
{
    const char *p = s;
    gboolean    quoted = FALSE;

    for (; *p; p++) {
        if (*p == '"')
            quoted = !quoted;
        else if (*p == ',' && !quoted)
            break;
    }
    *title = *p ? utf8(p + 1, -1) : NULL;
    *genre = extinf_attr(s, p, "group-title");
    *logo = extinf_attr(s, p, "tvg-logo");
    *homepage = extinf_attr(s, p, "homepage");
}

static void
parse_m3u(Playlist *pl, const char *data, gsize len, const char *base)
{
    char **lines = g_strsplit(data, "\n", -1);
    char  *title = NULL, *genre = NULL, *logo = NULL, *homepage = NULL;
    int    i;

    for (i = 0; lines[i]; i++) {
        char *l = g_strstrip(lines[i]);
        if (!*l)
            continue;
        if (g_ascii_strncasecmp(l, "#EXTINF:", 8) == 0) {
            g_free(title);
            g_free(genre);
            g_free(logo);
            g_free(homepage);
            parse_extinf(l + 8, &title, &genre, &logo, &homepage);
        } else if (g_ascii_strncasecmp(l, "#EXT-X-", 7) == 0) {
            pl->hls = TRUE;
        } else if (g_ascii_strncasecmp(l, "#PLAYLIST:", 10) == 0) {
            g_free(pl->title);
            pl->title = utf8(l + 10, -1);
        } else if (l[0] != '#') {
            PlEntry *e = add(pl, l, base, title, genre);
            if (e) {
                e->logo = logo ? playlist_resolve(logo, base) : NULL;
                e->homepage = homepage;
                g_free(logo);
            } else {
                g_free(logo);
                g_free(homepage);
            }
            title = genre = logo = homepage = NULL;
        }
    }
    g_free(title);
    g_free(genre);
    g_free(logo);
    g_free(homepage);
    g_strfreev(lines);
}

/* ---- .pls ------------------------------------------------------------- */

static int
cmp_num(gconstpointer a, gconstpointer b)
{
    return GPOINTER_TO_INT(a) - GPOINTER_TO_INT(b);
}

static void
parse_pls(Playlist *pl, const char *data, gsize len, const char *base)
{
    char      **lines = g_strsplit(data, "\n", -1);
    GHashTable *files = g_hash_table_new_full(NULL, NULL, NULL, g_free);
    GHashTable *titles = g_hash_table_new_full(NULL, NULL, NULL, g_free);
    GList      *keys, *l;
    int         i;

    for (i = 0; lines[i]; i++) {
        char *s = g_strstrip(lines[i]), *eq = strchr(s, '=');
        int   n;
        if (!eq)
            continue;
        *eq = '\0';
        if (g_ascii_strncasecmp(s, "File", 4) == 0 && (n = atoi(s + 4)) > 0)
            g_hash_table_replace(files, GINT_TO_POINTER(n), g_strdup(g_strstrip(eq + 1)));
        else if (g_ascii_strncasecmp(s, "Title", 5) == 0 && (n = atoi(s + 5)) > 0)
            g_hash_table_replace(titles, GINT_TO_POINTER(n), utf8(eq + 1, -1));
    }
    keys = g_list_sort(g_hash_table_get_keys(files), cmp_num);
    for (l = keys; l; l = l->next)
        add(pl, g_hash_table_lookup(files, l->data), base,
            g_strdup(g_hash_table_lookup(titles, l->data)), NULL);
    g_list_free(keys);
    g_hash_table_destroy(files);
    g_hash_table_destroy(titles);
    g_strfreev(lines);
}

/* ---- .xspf ------------------------------------------------------------ */

/* <track><location>, <title>, <image> (el ícono), <info> (la página) y
 * <meta rel="…#genre"> (el estilo, como lo exporta BatRadio) */
#define XSPF_GENRE_REL "https://github.com/asterismo/batradio#genre"

typedef struct {
    Playlist   *pl;
    const char *base;
    int         depth_track;   /* > 0 dentro de <track> */
    GString    *text;
    char       *loc, *title, *image, *info, *genre;
    gboolean    genre_meta;    /* dentro de <meta rel="…#genre"> */
} XspfCtx;

static void
x_clear(XspfCtx *x)
{
    g_free(x->loc);
    g_free(x->title);
    g_free(x->image);
    g_free(x->info);
    g_free(x->genre);
    x->loc = x->title = x->image = x->info = x->genre = NULL;
}

static void
x_start(GMarkupParseContext *c, const char *el, const char **an, const char **av,
        gpointer u, GError **e)
{
    XspfCtx *x = u;
    int      i;

    if (g_str_equal(el, "track")) {
        x->depth_track++;
        x_clear(x);
    } else if (g_str_equal(el, "meta")) {
        x->genre_meta = FALSE;
        for (i = 0; an[i]; i++)
            if (g_str_equal(an[i], "rel") && g_str_equal(av[i], XSPF_GENRE_REL))
                x->genre_meta = TRUE;
    }
    g_string_truncate(x->text, 0);
}

static void
x_set(char **dst, const char *text)
{
    g_free(*dst);
    *dst = utf8(text, -1);
}

static void
x_end(GMarkupParseContext *c, const char *el, gpointer u, GError **e)
{
    XspfCtx *x = u;

    if (g_str_equal(el, "location") && x->depth_track && !x->loc) {
        x->loc = g_strdup(g_strstrip(x->text->str));
    } else if (g_str_equal(el, "title")) {
        if (x->depth_track)
            x_set(&x->title, x->text->str);
        else if (!x->pl->title)
            x->pl->title = utf8(x->text->str, -1);
    } else if (x->depth_track && g_str_equal(el, "image")) {
        x_set(&x->image, x->text->str);
    } else if (x->depth_track && g_str_equal(el, "info")) {
        x_set(&x->info, x->text->str);
    } else if (x->depth_track && g_str_equal(el, "meta") && x->genre_meta) {
        x_set(&x->genre, x->text->str);
        x->genre_meta = FALSE;
    } else if (g_str_equal(el, "track")) {
        x->depth_track--;
        if (x->loc) {
            PlEntry *pe = add(x->pl, x->loc, x->base, x->title, x->genre);
            x->title = x->genre = NULL;
            if (pe) {
                pe->logo = x->image ? playlist_resolve(x->image, x->base) : NULL;
                pe->homepage = x->info;
                x->info = NULL;
            }
        }
        x_clear(x);
    }
    g_string_truncate(x->text, 0);
}

static void
x_text(GMarkupParseContext *c, const char *t, gsize len, gpointer u, GError **e)
{
    g_string_append_len(((XspfCtx *)u)->text, t, len);
}

static void
parse_xspf(Playlist *pl, const char *data, gsize len, const char *base)
{
    static const GMarkupParser parser = { x_start, x_end, x_text, NULL, NULL };
    XspfCtx              x = { pl, base, 0, g_string_new(NULL), NULL, NULL, NULL, NULL, NULL, FALSE };
    GMarkupParseContext *c = g_markup_parse_context_new(&parser, 0, &x, NULL);

    g_markup_parse_context_parse(c, data, len, NULL);   /* lo que se pudo leer, sirve */
    g_markup_parse_context_free(c);
    g_string_free(x.text, TRUE);
    x_clear(&x);
}

Playlist *
playlist_parse(const char *data, gsize len, PlKind kind, const char *base)
{
    Playlist *pl;
    char     *text;

    if (kind == PL_NONE)
        kind = playlist_sniff(data, len, NULL);
    if (kind == PL_NONE || !data)
        return NULL;
    pl = playlist_new();
    text = g_strndup(data, len);   /* terminado en \0; \r\n se limpia al partir */
    g_strdelimit(text, "\r", '\n');
    switch (kind) {
    case PL_M3U:  parse_m3u(pl, text, len, base);  break;
    case PL_PLS:  parse_pls(pl, text, len, base);  break;
    case PL_XSPF: parse_xspf(pl, text, len, base); break;
    default: break;
    }
    g_free(text);
    return pl;
}

Playlist *
playlist_load_file(const char *path, GError **err)
{
    char     *data;
    gsize     len;
    Playlist *pl;
    PlKind    kind;

    if (!g_file_get_contents(path, &data, &len, err))
        return NULL;
    kind = playlist_kind_from_name(path);
    if (kind == PL_NONE)
        kind = playlist_sniff(data, len, NULL);
    pl = playlist_parse(data, len, kind, path);
    g_free(data);
    return pl;
}
