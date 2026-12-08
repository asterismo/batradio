/* logos.c - los íconos de las radios
 *
 * Copyright (C) 2026 Santiago Roland Alvarez (@asterismo)
 * Licencia: GNU GPL v3 o posterior. Ver COPYING.
 *
 * Cada radio puede tener su ícono, de tres lugares (en este orden):
 *   1. el que elige el usuario (Elegir un ícono…), en ~/.config/batradio/logos/;
 *   2. el de la lista (tvg-logo="…" en la .m3u), bajado;
 *   3. el de su página web (homepage="…" en la .m3u, o el icy-url que manda
 *      la radio): el apple-touch-icon, la imagen og:image si es cuadrada,
 *      los <link rel="icon">, y si no, /favicon.ico.
 * Los bajados quedan en ~/.cache/batradio/logos/, como PNG de 96 px, con el
 * md5 de la dirección de la radio como nombre. Si no se encontró nada, se
 * anota (.none) y no se vuelve a buscar hasta dentro de una semana. Se baja
 * de a una radio por vez, en el hilo de fetch.c: la ventana no espera.
 */
#include <string.h>
#include <glib/gstdio.h>
#include "batradio.h"

#define LOGO_PX     96
#define RETRY_DAYS  7

typedef struct {
    char      *uri;       /* la radio */
    char      *homepage;
    GPtrArray *cands;     /* direcciones de imágenes para probar */
    guint      next;
    gboolean   html_done;
} Job;

static LogoReady   ready_cb;
static gpointer    ready_data;
static GQueue      queue = G_QUEUE_INIT;
static Job        *current;
static GHashTable *cache;     /* uri → GdkPixbuf de 96 px (o nada) */
static GHashTable *pending;   /* uri → 1, en la cola o bajándose */

static char *
key(const char *uri)
{
    return g_compute_checksum_for_string(G_CHECKSUM_MD5, uri, -1);
}

static char *
custom_path(const char *uri)
{
    char *k = key(uri), *f = g_strconcat(k, ".png", NULL);
    char *p = g_build_filename(g_get_user_config_dir(), BAT_APP, "logos", f, NULL);
    g_free(k);
    g_free(f);
    return p;
}

static char *
cache_path(const char *uri, const char *ext)
{
    char *k = key(uri), *f = g_strconcat(k, ext, NULL);
    char *p = g_build_filename(g_get_user_cache_dir(), BAT_APP, "logos", f, NULL);
    g_free(k);
    g_free(f);
    return p;
}

void
logos_init(LogoReady cb, gpointer data)
{
    ready_cb = cb;
    ready_data = data;
    cache = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_object_unref);
    pending = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
}

static GdkPixbuf *
base_pixbuf(const char *uri)
{
    GdkPixbuf *pb = g_hash_table_lookup(cache, uri);
    char      *p;

    if (pb)
        return pb;
    p = custom_path(uri);
    pb = gdk_pixbuf_new_from_file(p, NULL);
    g_free(p);
    if (!pb) {
        p = cache_path(uri, ".png");
        pb = gdk_pixbuf_new_from_file(p, NULL);
        g_free(p);
    }
    if (pb)
        g_hash_table_insert(cache, g_strdup(uri), pb);
    return pb;
}

/* El ícono de la radio, de size × size (nuevo: hay que hacerle unref), o NULL */
GdkPixbuf *
logos_get(const char *uri, int size)
{
    GdkPixbuf *pb;

    if (!uri || !(pb = base_pixbuf(uri)))
        return NULL;
    if (gdk_pixbuf_get_width(pb) == size && gdk_pixbuf_get_height(pb) == size)
        return g_object_ref(pb);
    return gdk_pixbuf_scale_simple(pb, size, size, GDK_INTERP_BILINEAR);
}

gboolean
logos_has_custom(const char *uri)
{
    char    *p = custom_path(uri);
    gboolean r = g_file_test(p, G_FILE_TEST_EXISTS);
    g_free(p);
    return r;
}

/* Cuadrado, de LOGO_PX, centrado sobre transparente */
static GdkPixbuf *
squared(GdkPixbuf *src)
{
    int        w = gdk_pixbuf_get_width(src), h = gdk_pixbuf_get_height(src);
    double     s = (double)LOGO_PX / MAX(w, h);
    int        nw = MAX(1, (int)(w * s + .5)), nh = MAX(1, (int)(h * s + .5));
    GdkPixbuf *dst = gdk_pixbuf_new(GDK_COLORSPACE_RGB, TRUE, 8, LOGO_PX, LOGO_PX);
    GdkPixbuf *sc = gdk_pixbuf_scale_simple(src, nw, nh, GDK_INTERP_HYPER);

    gdk_pixbuf_fill(dst, 0x00000000);
    gdk_pixbuf_copy_area(sc, 0, 0, nw, nh, dst, (LOGO_PX - nw) / 2, (LOGO_PX - nh) / 2);
    g_object_unref(sc);
    return dst;
}

static gboolean
save_logo(const char *uri, GdkPixbuf *src, char *(*where)(const char *), GError **err)
{
    GdkPixbuf *sq = squared(src);
    char      *p = where(uri), *dir = g_path_get_dirname(p);
    gboolean   ok;

    g_mkdir_with_parents(dir, 0700);
    ok = gdk_pixbuf_save(sq, p, "png", err, NULL);
    g_hash_table_replace(cache, g_strdup(uri), sq);
    g_free(dir);
    g_free(p);
    return ok;
}

static char *
cache_png(const char *uri)
{
    return cache_path(uri, ".png");
}

gboolean
logos_set_custom(const char *uri, const char *file, GError **err)
{
    GdkPixbuf *pb = gdk_pixbuf_new_from_file(file, err);
    gboolean   ok;

    if (!pb)
        return FALSE;
    ok = save_logo(uri, pb, custom_path, err);
    g_object_unref(pb);
    return ok;
}

void
logos_remove_custom(const char *uri)
{
    char *p = custom_path(uri);
    g_unlink(p);
    g_free(p);
    g_hash_table_remove(cache, uri);
}

/* ---- buscar en la página de la radio -------------------------------- */

/* el valor de un atributo dentro de una etiqueta (tag, en minúsculas en
 * low; los valores se copian de orig, que tiene el mismo largo) */
static char *
attr(const char *orig, const char *low, gsize from, gsize to, const char *name)
{
    char       *pat = g_strconcat(name, "=", NULL);
    const char *p = low + from, *end = low + to;
    char       *r = NULL;

    while ((p = strstr(p, pat)) && p < end) {
        if (p > low + from && !g_ascii_isspace(p[-1])) {
            p++;
            continue;
        }
        p += strlen(pat);
        if (*p == '"' || *p == '\'') {
            const char *q = strchr(p + 1, *p);
            if (q && q < end)
                r = g_strndup(orig + (p + 1 - low), q - p - 1);
        } else {
            gsize n = strcspn(p, " \t\r\n>");
            r = g_strndup(orig + (p - low), n);
        }
        break;
    }
    g_free(pat);
    return r;
}

static char *
absolute(const char *ref, const char *base)
{
    char *t, *r;

    if (!ref || !*ref)
        return NULL;
    if (g_str_has_prefix(ref, "//"))
        return g_strconcat("https:", ref, NULL);
    t = g_strdup(ref);
    g_strstrip(t);
    r = playlist_resolve(t, base);
    g_free(t);
    return r;
}

static int
icon_size(const char *sizes)
{
    return sizes ? atoi(sizes) : 0;   /* «180x180» → 180; «any» → 0 */
}

/* Las imágenes que valen la pena, de la mejor a la peor */
static void
parse_html(Job *j, const char *html, gsize len)
{
    char      *low = g_ascii_strdown(html, len);
    GPtrArray *touch = g_ptr_array_new(), *icons = g_ptr_array_new();
    GArray    *icon_px = g_array_new(FALSE, FALSE, sizeof(int));
    char      *og = NULL, *fav;
    const char *p = low;
    guint      i, k;

    while ((p = strstr(p, "<link")) || 0) {
        const char *e = strchr(p, '>');
        gsize       from = p - low, to;
        char       *rel, *href, *sizes;
        if (!e)
            break;
        to = e - low;
        rel = attr(html, low, from, to, "rel");
        href = attr(html, low, from, to, "href");
        sizes = attr(html, low, from, to, "sizes");
        if (rel && href) {
            char *r = g_ascii_strdown(rel, -1);
            char *u = absolute(href, j->homepage);
            if (u && strstr(r, "apple-touch-icon")) {
                g_ptr_array_add(touch, u);
            } else if (u && strstr(r, "icon") && !strstr(r, "mask")) {
                int px = icon_size(sizes);
                /* de mayor a menor */
                for (k = 0; k < icon_px->len && g_array_index(icon_px, int, k) >= px; k++)
                    ;
                g_ptr_array_insert(icons, k, u);
                g_array_insert_val(icon_px, k, px);
            } else {
                g_free(u);
            }
            g_free(r);
        }
        g_free(rel);
        g_free(href);
        g_free(sizes);
        p = e;
    }
    p = low;
    while (!og && (p = strstr(p, "<meta"))) {
        const char *e = strchr(p, '>');
        char       *prop;
        if (!e)
            break;
        prop = attr(html, low, p - low, e - low, "property");
        if (prop && g_ascii_strcasecmp(prop, "og:image") == 0) {
            char *c = attr(html, low, p - low, e - low, "content");
            og = absolute(c, j->homepage);
            g_free(c);
        }
        g_free(prop);
        p = e;
    }
    for (i = 0; i < touch->len; i++)
        g_ptr_array_add(j->cands, touch->pdata[i]);
    if (og)
        g_ptr_array_add(j->cands, og);
    for (i = 0; i < icons->len; i++)
        g_ptr_array_add(j->cands, icons->pdata[i]);
    fav = absolute("/favicon.ico", j->homepage);
    if (fav)
        g_ptr_array_add(j->cands, fav);
    g_ptr_array_free(touch, TRUE);
    g_ptr_array_free(icons, TRUE);
    g_array_free(icon_px, TRUE);
    g_free(low);
}

static GdkPixbuf *
decode(const char *data, gsize len)
{
    GdkPixbufLoader *l = gdk_pixbuf_loader_new();
    GdkPixbuf       *pb = NULL;

    if (gdk_pixbuf_loader_write(l, (const guchar *)data, len, NULL) &&
        gdk_pixbuf_loader_close(l, NULL)) {
        pb = gdk_pixbuf_loader_get_pixbuf(l);
        if (pb)
            g_object_ref(pb);
    } else {
        gdk_pixbuf_loader_close(l, NULL);
    }
    g_object_unref(l);
    return pb;
}

/* un ícono que sirve: al menos 16 px y más o menos cuadrado (no un banner) */
static gboolean
usable(GdkPixbuf *pb)
{
    int    w = gdk_pixbuf_get_width(pb), h = gdk_pixbuf_get_height(pb);
    double r = (double)w / h;
    return w >= 16 && h >= 16 && r > .6 && r < 1.67;
}

/* Para el buscador: una imagen bajada, como pixbuf (NULL si no sirve) */
GdkPixbuf *
logos_decode(const char *data, gsize len)
{
    GdkPixbuf *pb = data && len ? decode(data, len) : NULL;

    if (pb && !usable(pb)) {
        g_object_unref(pb);
        pb = NULL;
    }
    return pb;
}

/* El ícono que ya se bajó el buscador: se guarda y no se vuelve a bajar */
void
logos_put(const char *uri, GdkPixbuf *pb)
{
    if (!uri || !pb || logos_has_custom(uri))
        return;
    save_logo(uri, pb, cache_png, NULL);
    if (ready_cb)
        ready_cb(uri, ready_data);
}

static void job_next(void);

static void
job_free(Job *j)
{
    g_hash_table_remove(pending, j->uri);
    g_free(j->uri);
    g_free(j->homepage);
    g_ptr_array_unref(j->cands);
    g_free(j);
}

static void
job_end(gboolean found)
{
    Job *j = current;

    current = NULL;
    if (!found) {   /* anotar que no hay, para no buscar todos los días */
        char *p = cache_path(j->uri, ".none"), *dir = g_path_get_dirname(p);
        g_mkdir_with_parents(dir, 0700);
        g_file_set_contents(p, "", 0, NULL);
        g_free(dir);
        g_free(p);
    } else if (ready_cb) {
        ready_cb(j->uri, ready_data);
    }
    job_free(j);
    job_next();
}

static gboolean
try_data_uri(const char *u)
{
    const char *c = strchr(u, ',');
    gsize       n;
    guchar     *bin;
    GdkPixbuf  *pb;
    gboolean    ok = FALSE;

    if (!c || !strstr(u, ";base64"))
        return FALSE;
    bin = g_base64_decode(c + 1, &n);
    pb = decode((const char *)bin, n);
    if (pb && usable(pb))
        ok = save_logo(current->uri, pb, cache_png, NULL);
    if (pb)
        g_object_unref(pb);
    g_free(bin);
    return ok;
}

static void
on_image(const char *data, gsize len, const char *ctype, const char *error, gpointer user)
{
    GdkPixbuf *pb;

    if (!current)
        return;
    if (data && (pb = decode(data, len))) {
        gboolean ok = usable(pb) && save_logo(current->uri, pb, cache_png, NULL);
        g_object_unref(pb);
        if (ok) {
            job_end(TRUE);
            return;
        }
    }
    job_next();
}

static void
on_html(const char *data, gsize len, const char *ctype, const char *error, gpointer user)
{
    if (!current)
        return;
    current->html_done = TRUE;
    if (data)
        parse_html(current, data, len);
    else {   /* la página no anda: probar igual el favicon */
        char *fav = absolute("/favicon.ico", current->homepage);
        if (fav)
            g_ptr_array_add(current->cands, fav);
    }
    job_next();
}

static void
job_next(void)
{
    if (!current) {
        current = g_queue_pop_head(&queue);
        if (!current)
            return;
    }
    while (current->next < current->cands->len) {
        const char *u = g_ptr_array_index(current->cands, current->next++);
        if (g_str_has_prefix(u, "data:image")) {
            if (try_data_uri(u)) {
                job_end(TRUE);
                return;
            }
            continue;
        }
        if (uri_is_remote(u)) {
            fetch_url(u, 1024 * 1024, on_image, NULL);
            return;
        }
        if (g_str_has_prefix(u, "file://") || g_path_is_absolute(u)) {   /* un archivo local */
            char      *f = g_str_has_prefix(u, "file://") ? g_filename_from_uri(u, NULL, NULL) : g_strdup(u);
            GdkPixbuf *pb = f ? gdk_pixbuf_new_from_file(f, NULL) : NULL;
            g_free(f);
            if (pb) {
                gboolean ok = save_logo(current->uri, pb, cache_png, NULL);
                g_object_unref(pb);
                if (ok) {
                    job_end(TRUE);
                    return;
                }
            }
        }
    }
    if (!current->html_done && current->homepage && uri_is_remote(current->homepage)) {
        current->html_done = TRUE;
        fetch_url(current->homepage, 512 * 1024, on_html, NULL);
        return;
    }
    job_end(FALSE);
}

/* Buscar el ícono de una radio que no lo tiene (si hay de dónde, y si no se
 * buscó hace poco sin encontrar nada). force: aunque se haya buscado. */
void
logos_want(const char *uri, const char *logo_url, const char *homepage, gboolean force)
{
    Job       *j;
    char      *none;
    GStatBuf   st;

    if (!uri || base_pixbuf(uri) || g_hash_table_contains(pending, uri))
        return;
    if ((!logo_url || !*logo_url) && (!homepage || !uri_is_remote(homepage)))
        return;
    none = cache_path(uri, ".none");
    if (!force && g_stat(none, &st) == 0 &&
        (g_get_real_time() / G_USEC_PER_SEC) - st.st_mtime < RETRY_DAYS * 24 * 3600) {
        g_free(none);
        return;
    }
    g_unlink(none);
    g_free(none);
    j = g_new0(Job, 1);
    j->uri = g_strdup(uri);
    j->homepage = homepage && *homepage ? g_strdup(homepage) : NULL;
    j->cands = g_ptr_array_new_with_free_func(g_free);
    if (logo_url && *logo_url)
        g_ptr_array_add(j->cands, g_strdup(logo_url));
    g_hash_table_add(pending, g_strdup(uri));
    g_queue_push_tail(&queue, j);
    if (!current)
        job_next();
}

/* La radio cambió de dirección: su ícono (propio o bajado) la sigue */
void
logos_rename(const char *old_uri, const char *new_uri)
{
    char *a, *b;

    if (!old_uri || !new_uri || g_str_equal(old_uri, new_uri))
        return;
    a = custom_path(old_uri);
    b = custom_path(new_uri);
    g_rename(a, b);
    g_free(a);
    g_free(b);
    a = cache_path(old_uri, ".png");
    b = cache_path(new_uri, ".png");
    g_rename(a, b);
    g_free(a);
    g_free(b);
    g_hash_table_remove(cache, old_uri);
    g_hash_table_remove(cache, new_uri);
}
