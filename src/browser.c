/* browser.c - buscar radios en Radio Browser y agregarlas con un clic
 *
 * Copyright (C) 2026 Santiago Roland Alvarez (@asterismo)
 * Licencia: GNU GPL v3 o posterior. Ver COPYING.
 *
 * Radio Browser (https://www.radio-browser.info) es un directorio libre de
 * radios por internet, hecho por su comunidad, con decenas de miles de
 * radios. Su API no pide clave; hay varios servidores iguales, que se
 * averiguan preguntándole al DNS por all.api.radio-browser.info (y si no
 * contesta, se usan los de siempre). Se elige uno al azar y, si falla, el
 * siguiente. Como pide su documentación, cada vez que alguien escucha o
 * agrega una radio se avisa (/json/url/…): así saben cuáles se usan.
 *
 * La ventana: nombre, estilo (etiqueta), país y orden; la lista de
 * resultados con su ícono, de dónde es, sus estilos y la calidad; Escuchar
 * (sin agregarla), y Agregar, con el botón, o con un clic en el + del
 * renglón. Las que ya están en la lista llevan una tilde.
 *
 * BATRADIO_RB_SERVER=http://127.0.0.1:8765 usa otro servidor (para probar).
 */
#include <string.h>
#include <locale.h>
#include <netdb.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <json-glib/json-glib.h>
#include "batradio.h"

#define RB_DNS     "all.api.radio-browser.info"
#define RB_LIMIT   100
#define ICON_JOBS  4          /* íconos que se bajan a la vez */
#define BIG_PX     96

static const char *fallback[] = {
    "de1.api.radio-browser.info", "de2.api.radio-browser.info", "fi1.api.radio-browser.info", NULL
};

enum {
    R_MARK,     /* char*: GTK_STOCK_ADD o GTK_STOCK_APPLY (ya está en la lista) */
    R_LOGO,     /* GdkPixbuf de 24 px, o NULL */
    R_NAME, R_WHERE, R_TAGS, R_QUALITY,
    R_URL, R_URL2, R_HOME, R_FAVICON, R_UUID,
    R_BIG,      /* GdkPixbuf de hasta 96 px (para arriba y para guardarlo) */
    R_TIP,      /* markup */
    R_N
};

enum { C_LABEL, C_CODE, C_N };

typedef void (*RbDone)(JsonNode *root, const char *error, gpointer user);

typedef struct {
    char    *path;
    RbDone   done;
    gpointer user;
    guint    tries;
} Req;

typedef struct {
    char *favicon;
    guint gen;
} IconJob;

static struct {
    GtkWidget    *win, *name, *tag, *country, *order, *view, *status, *spinner;
    GtkWidget    *more, *listen, *add;
    GtkListStore *store, *countries;
    GtkTreeViewColumn *mark_col;
    GPtrArray    *servers;       /* NULL: todavía no se sabe */
    guint         server;
    GQueue        waiting;       /* pedidos hasta saber los servidores */
    gboolean      resolving;
    char         *code;          /* el país elegido ("" = todos) */
    guint         gen;           /* cada búsqueda nueva */
    int           offset;
    gboolean      loading;       /* llenando los combos: no buscar */
    GQueue        icons;
    int           icons_running;
    GHashTable   *icon_cache;    /* favicon → GdkPixbuf (BIG) o nada */
    GHashTable   *names;         /* código del país → nombre en el idioma del usuario */
} B;

/* ---- los servidores -------------------------------------------------- */

static void req_send(Req *r);

static gboolean
servers_ready(gpointer data)
{
    GPtrArray *names = data;
    guint      i;

    /* al azar, para repartir el trabajo; los de siempre, al final */
    for (i = names->len; i > 1; i--) {
        guint    j = g_random_int_range(0, i);
        gpointer t = names->pdata[i - 1];
        names->pdata[i - 1] = names->pdata[j];
        names->pdata[j] = t;
    }
    for (i = 0; fallback[i]; i++) {
        guint k;
        gboolean have = FALSE;
        for (k = 0; k < names->len; k++)
            have |= g_str_equal(names->pdata[k], fallback[i]);
        if (!have)
            g_ptr_array_add(names, g_strdup(fallback[i]));
    }
    B.servers = names;
    B.server = 0;
    B.resolving = FALSE;
    while (!g_queue_is_empty(&B.waiting))
        req_send(g_queue_pop_head(&B.waiting));
    return FALSE;
}

/* En un hilo: las direcciones de all.api.radio-browser.info y el nombre de
 * cada una (de1.api…, fi1.api…), que es el que va en https:// */
static gpointer
resolve_thread(gpointer data)
{
    GPtrArray      *names = g_ptr_array_new_with_free_func(g_free);
    struct addrinfo hints, *res = NULL, *ai;

    memset(&hints, 0, sizeof hints);
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    if (getaddrinfo(RB_DNS, "443", &hints, &res) == 0) {
        for (ai = res; ai; ai = ai->ai_next) {
            char  host[NI_MAXHOST];
            guint k;
            gboolean have = FALSE;
            if (getnameinfo(ai->ai_addr, ai->ai_addrlen, host, sizeof host, NULL, 0,
                            NI_NAMEREQD) != 0 || !g_str_has_suffix(host, ".radio-browser.info"))
                continue;
            for (k = 0; k < names->len; k++)
                have |= g_str_equal(names->pdata[k], host);
            if (!have)
                g_ptr_array_add(names, g_strdup(host));
        }
        freeaddrinfo(res);
    }
    g_idle_add(servers_ready, names);
    return NULL;
}

/* ---- los pedidos ----------------------------------------------------- */

static const char *
override(void)
{
    const char *s = g_getenv("BATRADIO_RB_SERVER");
    return s && *s ? s : NULL;
}

static void
req_free(Req *r)
{
    g_free(r->path);
    g_free(r);
}

static void
on_req(const char *data, gsize len, const char *ctype, const char *error, gpointer user)
{
    Req        *r = user;
    JsonParser *jp = NULL;
    GError     *err = NULL;
    char       *why = NULL;

    if (!error) {
        jp = json_parser_new();
        if (!json_parser_load_from_data(jp, data, len, &err)) {
            why = g_strdup(err->message);
            g_clear_error(&err);
        }
    } else {
        why = g_strdup(error);
    }
    if (why && !override() && ++r->tries < MIN(3, B.servers->len)) {
        g_free(why);                       /* probar con otro servidor */
        g_clear_object(&jp);
        B.server = (B.server + 1) % B.servers->len;
        req_send(r);
        return;
    }
    r->done(why ? NULL : json_parser_get_root(jp), why, r->user);
    g_clear_object(&jp);
    g_free(why);
    req_free(r);
}

static void
req_send(Req *r)
{
    char *url;

    if (override())
        url = g_strconcat(override(), r->path, NULL);
    else
        url = g_strdup_printf("https://%s%s", (char *)B.servers->pdata[B.server], r->path);
    fetch_url(url, 16 * 1024 * 1024, on_req, r);
    g_free(url);
}

static void
rb_get(const char *path, RbDone done, gpointer user)
{
    Req *r = g_new0(Req, 1);

    r->path = g_strdup(path);
    r->done = done;
    r->user = user;
    if (B.servers || override()) {
        req_send(r);
        return;
    }
    g_queue_push_tail(&B.waiting, r);
    if (!B.resolving) {
        B.resolving = TRUE;
        g_thread_unref(g_thread_new("rb-dns", resolve_thread, NULL));
    }
}

static void
ignore(JsonNode *root, const char *error, gpointer user)
{
}

/* que Radio Browser sepa que alguien eligió esta radio */
static void
count_click(const char *uuid)
{
    char *p;

    if (!uuid || !*uuid)
        return;
    p = g_strdup_printf("/json/url/%s", uuid);
    rb_get(p, ignore, NULL);
    g_free(p);
}

/* ---- leer el JSON (los campos cambiaron de tipo con los años) -------- */

static const char *
s_member(JsonObject *o, const char *name)
{
    JsonNode *n = json_object_get_member(o, name);

    if (n && JSON_NODE_HOLDS_VALUE(n) && json_node_get_value_type(n) == G_TYPE_STRING) {
        const char *s = json_node_get_string(n);
        return s && *s ? s : NULL;
    }
    return NULL;
}

static gint64
i_member(JsonObject *o, const char *name)
{
    JsonNode *n = json_object_get_member(o, name);
    GType     t;

    if (!n || !JSON_NODE_HOLDS_VALUE(n))
        return 0;
    t = json_node_get_value_type(n);
    if (t == G_TYPE_INT64)
        return json_node_get_int(n);
    if (t == G_TYPE_BOOLEAN)
        return json_node_get_boolean(n);
    if (t == G_TYPE_DOUBLE)
        return (gint64)json_node_get_double(n);
    if (t == G_TYPE_STRING)
        return g_ascii_strtoll(json_node_get_string(n), NULL, 10);
    return 0;
}

/* ---- los nombres de los países, en el idioma del usuario ------------- */

/* De iso-codes (Slackware: serie l; Debian: iso-codes), si está. */
static void
load_country_names(void)
{
    static const char *files[] = {
        "/usr/share/iso-codes/json/iso_3166-1.json",
        "/usr/local/share/iso-codes/json/iso_3166-1.json", NULL
    };
    JsonParser *jp = json_parser_new();
    int         i;

    B.names = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, g_free);
    for (i = 0; files[i]; i++) {
        JsonNode  *root;
        JsonArray *a;
        guint      k;
        if (!json_parser_load_from_file(jp, files[i], NULL))
            continue;
        root = json_parser_get_root(jp);
        if (!JSON_NODE_HOLDS_OBJECT(root) ||
            !json_object_has_member(json_node_get_object(root), "3166-1"))
            continue;
        a = json_object_get_array_member(json_node_get_object(root), "3166-1");
        for (k = 0; a && k < json_array_get_length(a); k++) {
            JsonObject *o = json_array_get_object_element(a, k);
            const char *code = s_member(o, "alpha_2");
            const char *name = s_member(o, "common_name");
            const char *tr;
            if (!name)
                name = s_member(o, "name");
            if (!code || !name)
                continue;
            tr = dgettext("iso_3166-1", name);
            if (tr == name)
                tr = dgettext("iso_3166", name);   /* iso-codes viejos */
            g_hash_table_insert(B.names, g_strdup(code), g_strdup(tr));
        }
        break;
    }
    g_object_unref(jp);
}

static const char *
country_name(const char *code, const char *api_name)
{
    const char *n = code ? g_hash_table_lookup(B.names, code) : NULL;
    return n ? n : api_name;
}

/* «es_UY.UTF-8» → «UY» */
static char *
locale_country(void)
{
    const char *l = setlocale(LC_MESSAGES, NULL);
    const char *u = l ? strchr(l, '_') : NULL;

    if (!u || strlen(u) < 3 || !g_ascii_isalpha(u[1]) || !g_ascii_isalpha(u[2]))
        return g_strdup("");
    return g_ascii_strup(u + 1, 2);
}

/* ---- los íconos de los resultados ------------------------------------ */

static void icons_next(void);

static GdkPixbuf *
fit(GdkPixbuf *pb, int px)
{
    int    w = gdk_pixbuf_get_width(pb), h = gdk_pixbuf_get_height(pb);
    double s = (double)px / MAX(w, h);

    if (s >= 1)
        return g_object_ref(pb);
    return gdk_pixbuf_scale_simple(pb, MAX(1, (int)(w * s + .5)), MAX(1, (int)(h * s + .5)),
                                   GDK_INTERP_HYPER);
}

static void
set_icon_rows(const char *favicon, GdkPixbuf *big)
{
    GtkTreeIter it;
    gboolean    valid;
    GdkPixbuf  *small;

    if (!big || !B.store)
        return;
    small = fit(big, 24);
    valid = gtk_tree_model_get_iter_first(GTK_TREE_MODEL(B.store), &it);
    while (valid) {
        char *f;
        gtk_tree_model_get(GTK_TREE_MODEL(B.store), &it, R_FAVICON, &f, -1);
        if (g_strcmp0(f, favicon) == 0)
            gtk_list_store_set(B.store, &it, R_LOGO, small, R_BIG, big, -1);
        g_free(f);
        valid = gtk_tree_model_iter_next(GTK_TREE_MODEL(B.store), &it);
    }
    g_object_unref(small);
}

static void
on_icon(const char *data, gsize len, const char *ctype, const char *error, gpointer user)
{
    IconJob   *j = user;
    GdkPixbuf *pb = error ? NULL : logos_decode(data, len), *big = NULL;

    if (pb) {
        big = fit(pb, BIG_PX);
        g_object_unref(pb);
    }
    g_hash_table_replace(B.icon_cache, g_strdup(j->favicon), big);
    set_icon_rows(j->favicon, big);
    g_free(j->favicon);
    g_free(j);
    B.icons_running--;
    icons_next();
}

static void
icons_next(void)
{
    while (B.icons_running < ICON_JOBS && !g_queue_is_empty(&B.icons)) {
        IconJob *j = g_queue_pop_head(&B.icons);
        if (j->gen != B.gen || g_hash_table_contains(B.icon_cache, j->favicon)) {
            if (j->gen == B.gen)
                set_icon_rows(j->favicon, g_hash_table_lookup(B.icon_cache, j->favicon));
            g_free(j->favicon);
            g_free(j);
            continue;
        }
        g_hash_table_insert(B.icon_cache, g_strdup(j->favicon), NULL);  /* bajándose */
        B.icons_running++;
        fetch_url(j->favicon, 512 * 1024, on_icon, j);
    }
}

static void
want_icon(const char *favicon)
{
    IconJob *j;

    if (!favicon || !uri_is_remote(favicon))
        return;
    if (g_hash_table_contains(B.icon_cache, favicon)) {
        set_icon_rows(favicon, g_hash_table_lookup(B.icon_cache, favicon));
        return;
    }
    j = g_new0(IconJob, 1);
    j->favicon = g_strdup(favicon);
    j->gen = B.gen;
    g_queue_push_tail(&B.icons, j);
}

/* ---- buscar ---------------------------------------------------------- */

static void
set_status(const char *text, gboolean busy)
{
    gtk_label_set_text(GTK_LABEL(B.status), text);
    if (busy) {
        gtk_widget_show(B.spinner);
        gtk_spinner_start(GTK_SPINNER(B.spinner));
    } else {
        gtk_spinner_stop(GTK_SPINNER(B.spinner));
        gtk_widget_hide(B.spinner);
    }
}

static const char *
mark_for(const char *url, const char *url2)
{
    return bat_has(url) || bat_has(url2) ? GTK_STOCK_APPLY : GTK_STOCK_ADD;
}

static char *
quality(JsonObject *o)
{
    const char *codec = s_member(o, "codec");
    gint64      kbps = i_member(o, "bitrate");
    GString    *s = g_string_new(NULL);

    if (i_member(o, "hls"))
        g_string_append(s, "HLS");
    else if (codec && g_ascii_strcasecmp(codec, "UNKNOWN") != 0)
        g_string_append(s, codec);
    if (kbps > 0)
        g_string_append_printf(s, "%s%d kbps", s->len ? " · " : "", (int)kbps);
    return g_string_free(s, FALSE);
}

/* «jazz,smooth jazz,lounge» → «jazz, smooth jazz, lounge» */
static char *
nice_tags(const char *tags)
{
    char **v = g_strsplit(tags ? tags : "", ",", -1);
    GString *s = g_string_new(NULL);
    int      i;

    for (i = 0; v[i]; i++) {
        g_strstrip(v[i]);
        if (*v[i])
            g_string_append_printf(s, "%s%s", s->len ? ", " : "", v[i]);
    }
    g_strfreev(v);
    return g_string_free(s, FALSE);
}

static void
update_buttons(void)
{
    GtkTreeSelection *sel = gtk_tree_view_get_selection(GTK_TREE_VIEW(B.view));
    int n = gtk_tree_selection_count_selected_rows(sel);

    gtk_widget_set_sensitive(B.listen, n == 1);
    gtk_widget_set_sensitive(B.add, n > 0);
}

static void
on_results(JsonNode *root, const char *error, gpointer user)
{
    guint      gen = GPOINTER_TO_UINT(user);
    JsonArray *a;
    guint      i, n = 0, len;
    char      *msg;

    if (gen != B.gen || !B.store)
        return;   /* ya se buscó otra cosa */
    if (!root || !JSON_NODE_HOLDS_ARRAY(root)) {
        msg = g_strdup_printf(_("Radio Browser could not be reached: %s"),
                              error ? error : _("the answer makes no sense"));
        set_status(msg, FALSE);
        g_free(msg);
        return;
    }
    a = json_node_get_array(root);
    len = json_array_get_length(a);
    for (i = 0; i < len; i++) {
        JsonObject *o = json_array_get_object_element(a, i);
        const char *url, *url2, *name, *code, *home, *fav;
        char       *tags, *q, *tip, *where;
        GtkTreeIter it;

        if (!o)
            continue;
        url = s_member(o, "url");
        url2 = s_member(o, "url_resolved");
        if (!url) {
            url = url2;
            url2 = NULL;
        }
        if (!url || !uri_is_remote(url))
            continue;
        name = s_member(o, "name");
        code = s_member(o, "countrycode");
        home = s_member(o, "homepage");
        fav = s_member(o, "favicon");
        tags = nice_tags(s_member(o, "tags"));
        q = quality(o);
        where = g_strdup(country_name(code, s_member(o, "country")));
        if (!where)
            where = g_strdup("");
        {
            char *e1 = g_markup_escape_text(name ? name : url, -1);
            char *e2 = g_markup_escape_text(tags, -1);
            char *e3 = g_markup_escape_text(home ? home : "", -1);
            char *e4 = g_markup_escape_text(url, -1);
            tip = g_strdup_printf("<b>%s</b>%s%s%s%s\n<small>%s</small>", e1,
                                  *tags ? "\n" : "", e2, home ? "\n" : "", e3, e4);
            g_free(e1); g_free(e2); g_free(e3); g_free(e4);
        }
        gtk_list_store_insert_with_values(B.store, &it, -1,
            R_MARK, mark_for(url, url2), R_NAME, name ? name : url, R_WHERE, where,
            R_TAGS, tags, R_QUALITY, q, R_URL, url, R_URL2, url2, R_HOME, home,
            R_FAVICON, fav, R_UUID, s_member(o, "stationuuid"), R_TIP, tip, -1);
        want_icon(fav);
        n++;
        g_free(tags);
        g_free(q);
        g_free(tip);
        g_free(where);
    }
    icons_next();
    n = gtk_tree_model_iter_n_children(GTK_TREE_MODEL(B.store), NULL);
    if (!n)
        msg = g_strdup(_("No station has that. Try with less words, or another country or style."));
    else
        msg = g_strdup_printf(ngettext("%u station.", "%u stations.", n), n);
    set_status(msg, FALSE);
    g_free(msg);
    gtk_widget_set_sensitive(B.more, len == RB_LIMIT);
    if (B.offset == 0 && n) {
        GtkTreePath *p = gtk_tree_path_new_first();
        gtk_tree_view_scroll_to_cell(GTK_TREE_VIEW(B.view), p, NULL, FALSE, 0, 0);
        gtk_tree_path_free(p);
    }
    update_buttons();
}

static void
search(gboolean more)
{
    static const char *orders[] = { "votes", "clickcount", "clicktrend", "name" };
    GString    *q = g_string_new("/json/stations/search?hidebroken=true");
    const char *name = gtk_entry_get_text(GTK_ENTRY(B.name));
    const char *tag = gtk_entry_get_text(GTK_ENTRY(gtk_bin_get_child(GTK_BIN(B.tag))));
    int         order = gtk_combo_box_get_active(GTK_COMBO_BOX(B.order));
    char       *e;

    if (order < 0 || order > 3)
        order = 0;
    if (more) {
        B.offset += RB_LIMIT;
    } else {
        B.gen++;
        B.offset = 0;
        gtk_list_store_clear(B.store);
    }
    if (*name) {
        e = g_uri_escape_string(g_strstrip(g_strdup(name)), NULL, FALSE);
        g_string_append_printf(q, "&name=%s", e);
        g_free(e);
    }
    if (*tag) {
        char *t = g_strstrip(g_ascii_strdown(tag, -1));
        e = g_uri_escape_string(t, NULL, FALSE);
        g_string_append_printf(q, "&tag=%s", e);
        g_free(e);
        g_free(t);
    }
    if (B.code && *B.code)
        g_string_append_printf(q, "&countrycode=%s", B.code);
    g_string_append_printf(q, "&order=%s&reverse=%s&limit=%d&offset=%d", orders[order],
                           order == 3 ? "false" : "true", RB_LIMIT, B.offset);
    set_status(_("Searching…"), TRUE);
    gtk_widget_set_sensitive(B.more, FALSE);
    rb_get(q->str, on_results, GUINT_TO_POINTER(B.gen));
    g_string_free(q, TRUE);
}

static void
on_search(GtkWidget *w, gpointer data)
{
    search(FALSE);
}

static void
on_more(GtkWidget *w, gpointer data)
{
    search(TRUE);
}

static void
on_country(GtkComboBox *c, gpointer data)
{
    GtkTreeIter it;
    char       *code;

    if (B.loading || !gtk_combo_box_get_active_iter(c, &it))
        return;
    gtk_tree_model_get(GTK_TREE_MODEL(B.countries), &it, C_CODE, &code, -1);
    g_free(B.code);
    B.code = code;
    g_free(prefs.rb_country);
    prefs.rb_country = g_strdup(code);
    search(FALSE);
}

static void
on_order(GtkComboBox *c, gpointer data)
{
    if (B.loading)
        return;
    prefs.rb_order = gtk_combo_box_get_active(c);
    search(FALSE);
}

static void
on_tag_changed(GtkComboBox *c, gpointer data)
{
    if (!B.loading && gtk_combo_box_get_active(c) >= 0)   /* se eligió de la lista */
        search(FALSE);
}

/* ---- los países y los estilos para elegir ----------------------------- */

static void
select_code(void)
{
    GtkTreeIter it;
    gboolean    valid = gtk_tree_model_get_iter_first(GTK_TREE_MODEL(B.countries), &it);

    B.loading = TRUE;
    while (valid) {
        char *c;
        gtk_tree_model_get(GTK_TREE_MODEL(B.countries), &it, C_CODE, &c, -1);
        if (g_strcmp0(c, B.code) == 0) {
            g_free(c);
            gtk_combo_box_set_active_iter(GTK_COMBO_BOX(B.country), &it);
            break;
        }
        g_free(c);
        valid = gtk_tree_model_iter_next(GTK_TREE_MODEL(B.countries), &it);
    }
    B.loading = FALSE;
}

typedef struct {
    char *label, *code, *key;
} Country;

static int
by_key(gconstpointer a, gconstpointer b)
{
    return strcmp((*(Country **)a)->key, (*(Country **)b)->key);
}

static void
on_countries(JsonNode *root, const char *error, gpointer user)
{
    JsonArray  *a;
    GPtrArray  *v;
    guint       i;
    GtkTreeIter it;

    if (!root || !JSON_NODE_HOLDS_ARRAY(root) || !B.countries)
        return;
    a = json_node_get_array(root);
    v = g_ptr_array_new();
    for (i = 0; i < json_array_get_length(a); i++) {
        JsonObject *o = json_array_get_object_element(a, i);
        const char *code = o ? s_member(o, "iso_3166_1") : NULL;
        const char *name;
        Country    *c;
        if (!code || strlen(code) != 2 || i_member(o, "stationcount") <= 0)
            continue;
        name = country_name(code, s_member(o, "name"));
        c = g_new0(Country, 1);
        c->code = g_ascii_strup(code, -1);
        c->label = g_strdup_printf("%s (%d)", name ? name : code, (int)i_member(o, "stationcount"));
        c->key = g_utf8_collate_key(c->label, -1);
        g_ptr_array_add(v, c);
    }
    g_ptr_array_sort(v, by_key);
    B.loading = TRUE;
    gtk_list_store_clear(B.countries);
    gtk_list_store_insert_with_values(B.countries, &it, -1, C_LABEL, _("All countries"),
                                      C_CODE, "", -1);
    for (i = 0; i < v->len; i++) {
        Country *c = v->pdata[i];
        gtk_list_store_insert_with_values(B.countries, &it, -1, C_LABEL, c->label,
                                          C_CODE, c->code, -1);
        g_free(c->code);
        g_free(c->label);
        g_free(c->key);
        g_free(c);
    }
    g_ptr_array_free(v, TRUE);
    B.loading = FALSE;
    select_code();
}

static int
by_name(gconstpointer a, gconstpointer b)
{
    return g_ascii_strcasecmp(*(char **)a, *(char **)b);
}

static void
on_tags(JsonNode *root, const char *error, gpointer user)
{
    JsonArray *a;
    GPtrArray *v;
    guint      i;

    if (!root || !JSON_NODE_HOLDS_ARRAY(root) || !B.tag)
        return;
    a = json_node_get_array(root);
    v = g_ptr_array_new_with_free_func(g_free);
    for (i = 0; i < json_array_get_length(a); i++) {
        JsonObject *o = json_array_get_object_element(a, i);
        const char *n = o ? s_member(o, "name") : NULL;
        if (n && g_utf8_strlen(n, -1) <= 24)
            g_ptr_array_add(v, g_strdup(n));
    }
    g_ptr_array_sort(v, by_name);
    B.loading = TRUE;
    for (i = 0; i < v->len; i++)
        gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(B.tag), v->pdata[i]);
    B.loading = FALSE;
    g_ptr_array_free(v, TRUE);
}

/* ---- escuchar y agregar ----------------------------------------------- */

static gboolean
add_row(GtkTreeIter *it)
{
    char      *url, *name, *where, *tags, *home, *fav, *uuid, *style;
    GdkPixbuf *big;
    gboolean   ok;

    gtk_tree_model_get(GTK_TREE_MODEL(B.store), it, R_URL, &url, R_NAME, &name, R_WHERE, &where,
                       R_TAGS, &tags, R_HOME, &home, R_FAVICON, &fav, R_UUID, &uuid,
                       R_BIG, &big, -1);
    style = bat_style_for(tags, where);
    ok = bat_add(url, name, style, fav, home, big);
    if (ok)
        count_click(uuid);
    gtk_list_store_set(B.store, it, R_MARK, GTK_STOCK_APPLY, -1);
    g_free(url); g_free(name); g_free(where); g_free(tags);
    g_free(home); g_free(fav); g_free(uuid); g_free(style);
    if (big)
        g_object_unref(big);
    return ok;
}

static void
listen_row(GtkTreeIter *it)
{
    char      *url, *name, *where, *tags, *home, *uuid, *style;
    GdkPixbuf *big;

    gtk_tree_model_get(GTK_TREE_MODEL(B.store), it, R_URL, &url, R_NAME, &name, R_WHERE, &where,
                       R_TAGS, &tags, R_HOME, &home, R_UUID, &uuid, R_BIG, &big, -1);
    style = bat_style_for(tags, where);
    bat_listen(url, name, style, home, big);
    count_click(uuid);
    g_free(url); g_free(name); g_free(where); g_free(tags);
    g_free(home); g_free(uuid); g_free(style);
    if (big)
        g_object_unref(big);
}

static void
on_add(GtkWidget *w, gpointer data)
{
    GtkTreeSelection *sel = gtk_tree_view_get_selection(GTK_TREE_VIEW(B.view));
    GList *rows = gtk_tree_selection_get_selected_rows(sel, NULL), *l;
    guint  added = 0;
    char  *msg;

    for (l = rows; l; l = l->next) {
        GtkTreeIter it;
        if (gtk_tree_model_get_iter(GTK_TREE_MODEL(B.store), &it, l->data) && add_row(&it))
            added++;
    }
    g_list_free_full(rows, (GDestroyNotify)gtk_tree_path_free);
    if (added)
        msg = g_strdup_printf(ngettext("%u station added to your list.",
                                       "%u stations added to your list.", added), added);
    else
        msg = g_strdup(_("It was already in your list."));
    set_status(msg, FALSE);
    g_free(msg);
}

static void
on_listen(GtkWidget *w, gpointer data)
{
    GtkTreeSelection *sel = gtk_tree_view_get_selection(GTK_TREE_VIEW(B.view));
    GList *rows = gtk_tree_selection_get_selected_rows(sel, NULL);
    GtkTreeIter it;

    if (rows && gtk_tree_model_get_iter(GTK_TREE_MODEL(B.store), &it, rows->data))
        listen_row(&it);
    g_list_free_full(rows, (GDestroyNotify)gtk_tree_path_free);
}

static void
on_row_activated(GtkTreeView *v, GtkTreePath *path, GtkTreeViewColumn *col, gpointer data)
{
    GtkTreeIter it;

    if (gtk_tree_model_get_iter(GTK_TREE_MODEL(B.store), &it, path))
        listen_row(&it);
}

/* un clic en el + de un renglón: se agrega */
static gboolean
on_view_press(GtkWidget *w, GdkEventButton *ev, gpointer data)
{
    GtkTreePath       *path;
    GtkTreeViewColumn *col;
    GtkTreeIter        it;

    if (ev->type != GDK_BUTTON_PRESS || ev->button != 1 || ev->window !=
        gtk_tree_view_get_bin_window(GTK_TREE_VIEW(w)))
        return FALSE;
    if (!gtk_tree_view_get_path_at_pos(GTK_TREE_VIEW(w), ev->x, ev->y, &path, &col, NULL, NULL))
        return FALSE;
    if (col == B.mark_col && gtk_tree_model_get_iter(GTK_TREE_MODEL(B.store), &it, path)) {
        char *name;
        char *msg;
        gtk_tree_model_get(GTK_TREE_MODEL(B.store), &it, R_NAME, &name, -1);
        msg = add_row(&it) ? g_strdup_printf(_("«%s» is now in your list."), name)
                           : g_strdup_printf(_("«%s» was already in your list."), name);
        set_status(msg, FALSE);
        g_free(msg);
        g_free(name);
        gtk_tree_path_free(path);
        return TRUE;
    }
    gtk_tree_path_free(path);
    return FALSE;
}

static gboolean
on_view_key(GtkWidget *w, GdkEventKey *ev, gpointer data)
{
    if (ev->keyval == GDK_Insert || ev->keyval == GDK_plus || ev->keyval == GDK_KP_Add) {
        on_add(NULL, NULL);
        return TRUE;
    }
    return FALSE;
}

/* un ícono genérico para las que no tienen */
static void
logo_cell(GtkTreeViewColumn *col, GtkCellRenderer *r, GtkTreeModel *m, GtkTreeIter *it,
          gpointer data)
{
    GdkPixbuf *pb;

    gtk_tree_model_get(m, it, R_LOGO, &pb, -1);
    if (pb) {
        g_object_set(r, "pixbuf", pb, "icon-name", NULL, NULL);
        g_object_unref(pb);
    } else {
        g_object_set(r, "pixbuf", NULL, "icon-name", "audio-x-generic", NULL);
    }
}

static void
on_response(GtkDialog *d, int resp, gpointer data)
{
    gtk_widget_hide(GTK_WIDGET(d));
    prefs_save();
}

static gboolean
on_link(GtkLabel *l, const char *uri, gpointer data)
{
    GError *err = NULL;

    if (!gtk_show_uri(gtk_widget_get_screen(GTK_WIDGET(l)), uri, GDK_CURRENT_TIME, &err)) {
        char *argv[] = { "xdg-open", (char *)uri, NULL };
        g_clear_error(&err);
        g_spawn_async(NULL, argv, NULL, G_SPAWN_SEARCH_PATH, NULL, NULL, NULL, NULL);
    }
    return TRUE;
}

/* ---- la ventana --------------------------------------------------------- */

static void
unref_maybe(gpointer p)
{
    if (p)
        g_object_unref(p);
}

static GtkWidget *
label_for(const char *text, GtkWidget *w)
{
    GtkWidget *l = gtk_label_new_with_mnemonic(text);

    gtk_misc_set_alignment(GTK_MISC(l), 1, .5);
    gtk_label_set_mnemonic_widget(GTK_LABEL(l), w);
    return l;
}

static GtkTreeViewColumn *
text_col(const char *title, int colid, int width, gboolean expand, gboolean dim)
{
    GtkCellRenderer   *r = gtk_cell_renderer_text_new();
    GtkTreeViewColumn *c = gtk_tree_view_column_new_with_attributes(title, r, "text", colid, NULL);

    g_object_set(r, "ellipsize", PANGO_ELLIPSIZE_END, NULL);
    if (dim)
        g_object_set(r, "foreground", "#777777", NULL);
    gtk_tree_view_column_set_resizable(c, TRUE);
    gtk_tree_view_column_set_sizing(c, GTK_TREE_VIEW_COLUMN_FIXED);
    gtk_tree_view_column_set_fixed_width(c, width);
    gtk_tree_view_column_set_expand(c, expand);
    return c;
}

static void
build(GtkWindow *parent)
{
    static const char *orders[] = {
        N_("Most voted"), N_("Most listened"), N_("Trending now"), N_("By name"),
    };
    GtkWidget         *ca, *table, *b, *sw, *hb, *link, *hint;
    GtkCellRenderer   *r;
    GtkTreeViewColumn *c;
    GtkTreeIter        it;
    int                i;

    load_country_names();
    B.icon_cache = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, unref_maybe);
    B.code = prefs.rb_country ? g_strdup(prefs.rb_country) : locale_country();

    B.win = gtk_dialog_new_with_buttons(_("Search Stations on the Internet"), parent,
                                        GTK_DIALOG_DESTROY_WITH_PARENT, NULL);
    gtk_window_set_role(GTK_WINDOW(B.win), "buscador");
    gtk_window_set_default_size(GTK_WINDOW(B.win), 820, 560);
    gtk_window_set_icon_name(GTK_WINDOW(B.win), BAT_APP);
    gtk_dialog_set_has_separator(GTK_DIALOG(B.win), FALSE);
    ca = gtk_dialog_get_content_area(GTK_DIALOG(B.win));
    gtk_container_set_border_width(GTK_CONTAINER(B.win), 6);
    gtk_box_set_spacing(GTK_BOX(ca), 6);

    /* qué buscar */
    table = gtk_table_new(2, 5, FALSE);
    gtk_table_set_row_spacings(GTK_TABLE(table), 4);
    gtk_table_set_col_spacings(GTK_TABLE(table), 6);
    gtk_container_set_border_width(GTK_CONTAINER(table), 4);

    B.name = gtk_entry_new();
    gtk_widget_set_tooltip_text(B.name, _("All or part of the name of the station"));
    g_signal_connect(B.name, "activate", G_CALLBACK(on_search), NULL);
    gtk_table_attach(GTK_TABLE(table), label_for(_("_Name:"), B.name), 0, 1, 0, 1, GTK_FILL, 0, 0, 0);
    gtk_table_attach(GTK_TABLE(table), B.name, 1, 2, 0, 1, GTK_EXPAND | GTK_FILL, 0, 0, 0);

    B.tag = gtk_combo_box_text_new_with_entry();
    gtk_widget_set_tooltip_text(B.tag, _("A style, as the stations call it: jazz, rock, tango, news…"));
    g_signal_connect(gtk_bin_get_child(GTK_BIN(B.tag)), "activate", G_CALLBACK(on_search), NULL);
    g_signal_connect(B.tag, "changed", G_CALLBACK(on_tag_changed), NULL);
    gtk_table_attach(GTK_TABLE(table), label_for(_("_Style:"), B.tag), 2, 3, 0, 1, GTK_FILL, 0, 0, 0);
    gtk_table_attach(GTK_TABLE(table), B.tag, 3, 4, 0, 1, GTK_EXPAND | GTK_FILL, 0, 0, 0);

    B.countries = gtk_list_store_new(C_N, G_TYPE_STRING, G_TYPE_STRING);
    gtk_list_store_insert_with_values(B.countries, &it, -1, C_LABEL, _("All countries"),
                                      C_CODE, "", -1);
    if (B.code && *B.code) {   /* hasta que llegue la lista de países */
        const char *n = country_name(B.code, B.code);
        gtk_list_store_insert_with_values(B.countries, &it, -1, C_LABEL, n, C_CODE, B.code, -1);
    }
    B.country = gtk_combo_box_new_with_model(GTK_TREE_MODEL(B.countries));
    r = gtk_cell_renderer_text_new();
    gtk_cell_layout_pack_start(GTK_CELL_LAYOUT(B.country), r, TRUE);
    gtk_cell_layout_add_attribute(GTK_CELL_LAYOUT(B.country), r, "text", C_LABEL);
    gtk_combo_box_set_wrap_width(GTK_COMBO_BOX(B.country), 3);
    select_code();
    g_signal_connect(B.country, "changed", G_CALLBACK(on_country), NULL);
    gtk_table_attach(GTK_TABLE(table), label_for(_("_Country:"), B.country), 0, 1, 1, 2, GTK_FILL, 0, 0, 0);
    gtk_table_attach(GTK_TABLE(table), B.country, 1, 2, 1, 2, GTK_EXPAND | GTK_FILL, 0, 0, 0);

    B.order = gtk_combo_box_text_new();
    for (i = 0; i < 4; i++)
        gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(B.order), _(orders[i]));
    gtk_combo_box_set_active(GTK_COMBO_BOX(B.order), CLAMP(prefs.rb_order, 0, 3));
    g_signal_connect(B.order, "changed", G_CALLBACK(on_order), NULL);
    gtk_table_attach(GTK_TABLE(table), label_for(_("_Order:"), B.order), 2, 3, 1, 2, GTK_FILL, 0, 0, 0);
    gtk_table_attach(GTK_TABLE(table), B.order, 3, 4, 1, 2, GTK_EXPAND | GTK_FILL, 0, 0, 0);

    b = gtk_button_new_from_stock(GTK_STOCK_FIND);
    gtk_button_set_label(GTK_BUTTON(b), _("_Search"));
    gtk_button_set_use_underline(GTK_BUTTON(b), TRUE);
    g_signal_connect(b, "clicked", G_CALLBACK(on_search), NULL);
    gtk_table_attach(GTK_TABLE(table), b, 4, 5, 0, 2, GTK_FILL, GTK_FILL, 0, 0);
    gtk_box_pack_start(GTK_BOX(ca), table, FALSE, FALSE, 0);

    /* los resultados */
    B.store = gtk_list_store_new(R_N, G_TYPE_STRING, GDK_TYPE_PIXBUF,
                                 G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING,
                                 G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING,
                                 G_TYPE_STRING, GDK_TYPE_PIXBUF, G_TYPE_STRING);
    B.view = gtk_tree_view_new_with_model(GTK_TREE_MODEL(B.store));
    gtk_tree_view_set_rules_hint(GTK_TREE_VIEW(B.view), TRUE);
    gtk_tree_view_set_tooltip_column(GTK_TREE_VIEW(B.view), R_TIP);
    gtk_tree_view_set_fixed_height_mode(GTK_TREE_VIEW(B.view), FALSE);
    gtk_tree_view_set_search_column(GTK_TREE_VIEW(B.view), R_NAME);
    gtk_tree_selection_set_mode(gtk_tree_view_get_selection(GTK_TREE_VIEW(B.view)),
                                GTK_SELECTION_MULTIPLE);

    r = gtk_cell_renderer_pixbuf_new();
    g_object_set(r, "stock-size", GTK_ICON_SIZE_MENU, "xpad", 4, NULL);
    B.mark_col = gtk_tree_view_column_new_with_attributes("", r, "stock-id", R_MARK, NULL);
    gtk_tree_view_append_column(GTK_TREE_VIEW(B.view), B.mark_col);

    c = gtk_tree_view_column_new();
    gtk_tree_view_column_set_title(c, _("Station"));
    r = gtk_cell_renderer_pixbuf_new();
    g_object_set(r, "width", 28, "height", 26, "stock-size", GTK_ICON_SIZE_LARGE_TOOLBAR, NULL);
    gtk_tree_view_column_pack_start(c, r, FALSE);
    gtk_tree_view_column_set_cell_data_func(c, r, logo_cell, NULL, NULL);
    r = gtk_cell_renderer_text_new();
    g_object_set(r, "ellipsize", PANGO_ELLIPSIZE_END, NULL);
    gtk_tree_view_column_pack_start(c, r, TRUE);
    gtk_tree_view_column_add_attribute(c, r, "text", R_NAME);
    gtk_tree_view_column_set_resizable(c, TRUE);
    gtk_tree_view_column_set_sizing(c, GTK_TREE_VIEW_COLUMN_FIXED);
    gtk_tree_view_column_set_fixed_width(c, 290);
    gtk_tree_view_column_set_expand(c, TRUE);
    gtk_tree_view_append_column(GTK_TREE_VIEW(B.view), c);
    gtk_tree_view_append_column(GTK_TREE_VIEW(B.view), text_col(_("Country"), R_WHERE, 110, FALSE, FALSE));
    gtk_tree_view_append_column(GTK_TREE_VIEW(B.view), text_col(_("Styles"), R_TAGS, 190, TRUE, TRUE));
    gtk_tree_view_append_column(GTK_TREE_VIEW(B.view), text_col(_("Quality"), R_QUALITY, 110, FALSE, TRUE));

    g_signal_connect(B.view, "row-activated", G_CALLBACK(on_row_activated), NULL);
    g_signal_connect(B.view, "button-press-event", G_CALLBACK(on_view_press), NULL);
    g_signal_connect(B.view, "key-press-event", G_CALLBACK(on_view_key), NULL);
    g_signal_connect_swapped(gtk_tree_view_get_selection(GTK_TREE_VIEW(B.view)), "changed",
                             G_CALLBACK(update_buttons), NULL);

    sw = gtk_scrolled_window_new(NULL, NULL);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(sw), GTK_POLICY_AUTOMATIC, GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_shadow_type(GTK_SCROLLED_WINDOW(sw), GTK_SHADOW_IN);
    gtk_container_add(GTK_CONTAINER(sw), B.view);
    gtk_box_pack_start(GTK_BOX(ca), sw, TRUE, TRUE, 0);

    /* abajo: cómo se usa, lo que pasa, y de dónde sale */
    hint = gtk_label_new(_("Double click: listen without adding it.  "
                           "The + of each row (or Insert): add it to your list."));
    gtk_misc_set_alignment(GTK_MISC(hint), 0, .5);
    gtk_label_set_ellipsize(GTK_LABEL(hint), PANGO_ELLIPSIZE_END);
    gtk_widget_set_sensitive(hint, FALSE);
    gtk_box_pack_start(GTK_BOX(ca), hint, FALSE, FALSE, 0);

    hb = gtk_hbox_new(FALSE, 6);
    B.spinner = gtk_spinner_new();
    gtk_box_pack_start(GTK_BOX(hb), B.spinner, FALSE, FALSE, 0);
    B.status = gtk_label_new("");
    gtk_misc_set_alignment(GTK_MISC(B.status), 0, .5);
    gtk_label_set_ellipsize(GTK_LABEL(B.status), PANGO_ELLIPSIZE_END);
    gtk_box_pack_start(GTK_BOX(hb), B.status, TRUE, TRUE, 0);
    link = gtk_label_new(NULL);
    {
        char *m = g_markup_printf_escaped("<small>%s <a href=\"https://www.radio-browser.info\">"
                                          "radio-browser.info</a></small>", _("From"));
        gtk_label_set_markup(GTK_LABEL(link), m);
        g_free(m);
    }
    gtk_widget_set_tooltip_text(link, _("A free directory of internet radio, made by its community"));
    g_signal_connect(link, "activate-link", G_CALLBACK(on_link), NULL);
    gtk_box_pack_end(GTK_BOX(hb), link, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(ca), hb, FALSE, FALSE, 0);

    /* los botones */
    B.more = gtk_button_new_with_mnemonic(_("_More Results"));
    gtk_button_set_image(GTK_BUTTON(B.more), gtk_image_new_from_stock(GTK_STOCK_GO_DOWN, GTK_ICON_SIZE_BUTTON));
    gtk_widget_set_tooltip_text(B.more, _("The next 100"));
    g_signal_connect(B.more, "clicked", G_CALLBACK(on_more), NULL);
    gtk_box_pack_start(GTK_BOX(gtk_dialog_get_action_area(GTK_DIALOG(B.win))), B.more, FALSE, FALSE, 0);
    gtk_button_box_set_child_secondary(GTK_BUTTON_BOX(gtk_dialog_get_action_area(GTK_DIALOG(B.win))),
                                       B.more, TRUE);

    B.listen = gtk_button_new_with_mnemonic(_("_Listen"));
    gtk_button_set_image(GTK_BUTTON(B.listen), gtk_image_new_from_stock(GTK_STOCK_MEDIA_PLAY, GTK_ICON_SIZE_BUTTON));
    gtk_widget_set_tooltip_text(B.listen, _("Listen to it without adding it to your list"));
    g_signal_connect(B.listen, "clicked", G_CALLBACK(on_listen), NULL);
    gtk_box_pack_start(GTK_BOX(gtk_dialog_get_action_area(GTK_DIALOG(B.win))), B.listen, FALSE, FALSE, 0);

    B.add = gtk_button_new_with_mnemonic(_("_Add to the List"));
    gtk_button_set_image(GTK_BUTTON(B.add), gtk_image_new_from_stock(GTK_STOCK_ADD, GTK_ICON_SIZE_BUTTON));
    gtk_widget_set_tooltip_text(B.add, _("Add the chosen stations to your list"));
    g_signal_connect(B.add, "clicked", G_CALLBACK(on_add), NULL);
    gtk_box_pack_start(GTK_BOX(gtk_dialog_get_action_area(GTK_DIALOG(B.win))), B.add, FALSE, FALSE, 0);

    gtk_dialog_add_button(GTK_DIALOG(B.win), GTK_STOCK_CLOSE, GTK_RESPONSE_CLOSE);
    g_signal_connect(B.win, "response", G_CALLBACK(on_response), NULL);
    g_signal_connect(B.win, "delete-event", G_CALLBACK(gtk_widget_hide_on_delete), NULL);

    gtk_widget_show_all(ca);
    gtk_widget_hide(B.spinner);
    update_buttons();
    gtk_widget_set_sensitive(B.more, FALSE);

    rb_get("/json/countries", on_countries, NULL);
    rb_get("/json/tags?order=stationcount&reverse=true&hidebroken=true&limit=80", on_tags, NULL);
    search(FALSE);   /* de entrada: las más votadas del país del usuario */
}

void
browser_show(GtkWindow *parent)
{
    if (!B.win)
        build(parent);
    gtk_window_present(GTK_WINDOW(B.win));
    gtk_widget_grab_focus(B.name);
}

void
browser_list_changed(void)
{
    GtkTreeIter it;
    gboolean    valid;

    if (!B.store)
        return;
    valid = gtk_tree_model_get_iter_first(GTK_TREE_MODEL(B.store), &it);
    while (valid) {
        char *u, *u2;
        gtk_tree_model_get(GTK_TREE_MODEL(B.store), &it, R_URL, &u, R_URL2, &u2, -1);
        gtk_list_store_set(B.store, &it, R_MARK, mark_for(u, u2), -1);
        g_free(u);
        g_free(u2);
        valid = gtk_tree_model_iter_next(GTK_TREE_MODEL(B.store), &it);
    }
}
