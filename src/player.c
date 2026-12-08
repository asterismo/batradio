/* player.c - el reproductor: GStreamer (playbin), listas y reconexión
 *
 * Copyright (C) 2026 Santiago Roland Alvarez (@asterismo)
 * Licencia: GNU GPL v3 o posterior. Ver COPYING.
 *
 * - Si la dirección es una lista (.pls, .m3u, .xspf) se baja con libcurl y
 *   se prueban sus direcciones en orden (las radios dan varios servidores
 *   de repuesto). Si una dirección sin extensión resulta ser una lista, se
 *   descubre al fallar y se hace lo mismo.
 * - El sonido pasa por un filtro propio: identity (avisa cada vez que
 *   llega sonido: si deja de llegar 20 s, se vuelve a conectar), el
 *   ecualizador de 10 bandas y spectrum, que da las barritas.
 * - Si se corta, vuelve a conectar sola: a los 2, 4, 8, 15 y 30 s, y
 *   después cada 30 s, hasta 12 intentos.
 * - Si falta un plugin de GStreamer, dice cuál y en qué paquete está.
 */
#include <string.h>
#include <math.h>
#include <gst/pbutils/missing-plugins.h>
#include "batradio.h"

#define MAX_ATTEMPTS   12
#define SILENCE_SECS   20   /* sonando, sin datos: se cortó */
#define CONNECT_SECS   30   /* conectando sin respuesta */
#define BUFFER_SECS    60   /* cargando sin terminar */
#define STEADY_SECS    60   /* después de esto sonando, se olvidan los intentos */
#define PLAYLIST_MAX   (512 * 1024)
#define PROBE_MAX      (64 * 1024)

static const int retry_delays[] = { 2, 4, 8, 15, 30 };

struct Player {
    GstElement  *pb;
    GstElement  *filter;
    GstElement  *eq;           /* equalizer-10bands, o NULL si no está */
    GstElement  *spec;         /* spectrum, o NULL */
    PlayerSpectrum spec_cb;
    gpointer     spec_data;
    float        spec_out[PLAYER_BARS];
    PlayerNotify notify;
    gpointer     data;

    char        *location;     /* lo que eligió el usuario */
    GPtrArray   *cands;        /* direcciones para probar (de la lista) */
    guint        cand;
    guint        gen;          /* para descartar respuestas viejas de fetch */
    gboolean     want;         /* el usuario quiere que suene */
    gboolean     probed;       /* ya se probó leerla como lista */
    gboolean     got_audio;    /* esta conexión llegó a sonar */
    gboolean     from_list;    /* cands salió de una lista (se vuelve a pedir al reintentar) */

    PlayerState  state;
    gint64       state_since;  /* segundos (monotónico) */
    gint64       playing_since;
    gint         last_data;    /* segundos; lo escribe el hilo de GStreamer */
    int          buffer;
    int          attempt;
    gint64       retry_at;
    guint        tick_id;

    char        *title, *station, *genre, *homepage, *codec;
    char        *artist_tag, *title_tag;
    guint        bitrate, nominal;
    char        *error, *missing;
    double       volume;
    gboolean     mute;
};

static void start(Player *p, guint i);
static void resolve(Player *p);
static void failure(Player *p, const char *what, GError *err);

static gint64
now_s(void)
{
    return g_get_monotonic_time() / G_USEC_PER_SEC;
}

static void
changed(Player *p)
{
    if (p->notify)
        p->notify(p, p->data);
}

static void
set_state(Player *p, PlayerState s)
{
    if (p->state != s) {
        p->state = s;
        p->state_since = now_s();
    }
    changed(p);
}

static void
set_str(char **dst, const char *s)
{
    if (s && !*s)
        s = NULL;
    if (g_strcmp0(*dst, s) == 0)
        return;
    g_free(*dst);
    *dst = g_strdup(s);
}

static void
clear_meta(Player *p)
{
    set_str(&p->title, NULL);
    set_str(&p->station, NULL);
    set_str(&p->genre, NULL);
    set_str(&p->homepage, NULL);
    set_str(&p->codec, NULL);
    set_str(&p->artist_tag, NULL);
    set_str(&p->title_tag, NULL);
    p->bitrate = p->nominal = 0;
}

static void
pipeline_stop(Player *p)
{
    gst_element_set_state(p->pb, GST_STATE_NULL);
    p->buffer = 0;
}

/* ---- GStreamer ---------------------------------------------------------- */

static GstPadProbeReturn
on_buffer(GstPad *pad, GstPadProbeInfo *info, gpointer data)
{
    Player *p = data;
    g_atomic_int_set(&p->last_data, (gint)now_s());
    return GST_PAD_PROBE_OK;
}

static void
on_source_setup(GstElement *pb, GstElement *src, Player *p)
{
    GObjectClass *k = G_OBJECT_GET_CLASS(src);

    if (g_object_class_find_property(k, "user-agent"))
        g_object_set(src, "user-agent", BAT_USER_AGENT, NULL);
    if (g_object_class_find_property(k, "iradio-mode"))
        g_object_set(src, "iradio-mode", TRUE, NULL);   /* pedir los títulos (ICY) */
}

/* «Artista - Tema» o lo que mande la radio; nada si es vacío o repite el nombre */
static void
update_title(Player *p)
{
    char *t = NULL;

    if (p->title_tag && p->artist_tag && !strstr(p->title_tag, p->artist_tag))
        t = g_strdup_printf("%s - %s", p->artist_tag, p->title_tag);
    else if (p->title_tag)
        t = g_strdup(p->title_tag);
    if (t) {
        g_strstrip(t);
        if (!*t || g_str_equal(t, "-") || (p->station && g_str_equal(t, p->station))) {
            g_free(t);
            t = NULL;
        }
    }
    set_str(&p->title, t);
    g_free(t);
}

static void
on_tags(Player *p, GstTagList *tags)
{
    char *s;
    guint u;

    if (!tags)
        return;
    if (gst_tag_list_get_string(tags, GST_TAG_ORGANIZATION, &s)) {   /* icy-name */
        set_str(&p->station, g_strstrip(s));
        g_free(s);
    }
    if (gst_tag_list_get_string(tags, GST_TAG_GENRE, &s)) {          /* icy-genre */
        set_str(&p->genre, g_strstrip(s));
        g_free(s);
    }
    if (gst_tag_list_get_string(tags, GST_TAG_HOMEPAGE, &s) ||       /* icy-url */
        gst_tag_list_get_string(tags, GST_TAG_LOCATION, &s)) {
        const char *cur = p->cands && p->cand < p->cands->len
                          ? g_ptr_array_index(p->cands, p->cand) : NULL;
        g_strstrip(s);
        if (uri_is_remote(s) && g_strcmp0(s, cur) != 0)   /* no la del sonido mismo */
            set_str(&p->homepage, s);
        g_free(s);
    }
    if (gst_tag_list_get_string(tags, GST_TAG_AUDIO_CODEC, &s)) {
        set_str(&p->codec, s);
        g_free(s);
    }
    if (gst_tag_list_get_uint(tags, GST_TAG_NOMINAL_BITRATE, &u) && u)
        p->nominal = u;
    if (gst_tag_list_get_uint(tags, GST_TAG_BITRATE, &u) && u)
        p->bitrate = u;
    if (gst_tag_list_get_string(tags, GST_TAG_ARTIST, &s)) {
        set_str(&p->artist_tag, s);
        g_free(s);
    }
    if (gst_tag_list_get_string(tags, GST_TAG_TITLE, &s)) {          /* StreamTitle */
        set_str(&p->title_tag, s);
        g_free(s);
    }
    update_title(p);
    changed(p);
}

/* qué paquete trae lo que falta, en Slackware y en Debian/Ubuntu */
static char *
missing_hint(const char *detail, const char *desc)
{
    const char *pkgs;

    if (!detail)
        detail = "";
    if (strstr(detail, "audio/mpeg") && (strstr(detail, "mpegversion=(int)4") ||
                                         strstr(detail, "mpegversion=(int)2")))
        pkgs = _("gst-plugins-libav (Slackware) or gstreamer1.0-libav (Debian, Ubuntu)");
    else if (strstr(detail, "audio/mpeg"))
        pkgs = _("gst-plugins-good (Slackware) or gstreamer1.0-plugins-good (Debian, Ubuntu)");
    else if (strstr(detail, "hls"))
        pkgs = _("gst-plugins-bad-free (Slackware) or gstreamer1.0-plugins-bad (Debian, Ubuntu)");
    else if (strstr(detail, "urisource-http"))
        pkgs = _("gst-plugins-good and glib-networking (Slackware) or gstreamer1.0-plugins-good "
                 "and glib-networking (Debian, Ubuntu)");
    else if (strstr(detail, "vorbis") || strstr(detail, "opus") || strstr(detail, "ogg"))
        pkgs = _("gst-plugins-base (Slackware) or gstreamer1.0-plugins-base (Debian, Ubuntu)");
    else
        pkgs = _("gst-plugins-good, gst-plugins-bad-free and gst-plugins-libav (Slackware), or "
                 "gstreamer1.0-plugins-good, -bad and -libav (Debian, Ubuntu)");
    /* TRANSLATORS: %s: lo que falta («AAC decoder»); %s: los paquetes */
    return g_strdup_printf(_("GStreamer is missing: %s. It comes in %s."),
                           desc ? desc : detail, pkgs);
}

/* Los datos que da el servidor (icy-name, icy-genre, icy-url) llegan
 * como etiquetas del flujo, no como mensajes: playbin avisa con
 * audio-tags-changed, desde el hilo de GStreamer. */
static gboolean
read_stream_tags(gpointer data)
{
    Player     *p = data;
    GstTagList *tags = NULL;

    g_signal_emit_by_name(p->pb, "get-audio-tags", 0, &tags);
    if (tags) {
        on_tags(p, tags);
        gst_tag_list_unref(tags);
    }
    return FALSE;
}

static void
on_audio_tags(GstElement *pb, int stream, Player *p)
{
    g_idle_add(read_stream_tags, p);
}

/* ---- el espectro: de 512 bandas lineales a PLAYER_BARS logarítmicas ---- */

static void
on_spectrum(Player *p, const GstStructure *st)
{
    const GValue *mags = gst_structure_get_value(st, "magnitude");
    guint         n, i, b;
    int           rate = 44100;
    GstPad       *pad;
    GstCaps      *caps;

    if (!mags || !p->spec_cb || p->state != PS_PLAYING)
        return;
    n = gst_value_list_get_size(mags);
    if (!n)
        return;
    pad = gst_element_get_static_pad(p->spec, "sink");
    caps = pad ? gst_pad_get_current_caps(pad) : NULL;
    if (caps) {
        gst_structure_get_int(gst_caps_get_structure(caps, 0), "rate", &rate);
        gst_caps_unref(caps);
    }
    if (pad)
        gst_object_unref(pad);
    for (b = 0; b < PLAYER_BARS; b++) {
        /* de 32 Hz a 16 kHz, cada barra un poco más de media octava */
        double lo = 32 * pow(500.0, (double)b / PLAYER_BARS);
        double hi = 32 * pow(500.0, (double)(b + 1) / PLAYER_BARS);
        double bin = rate / 2.0 / n;
        guint  i0 = (guint)(lo / bin), i1 = (guint)(hi / bin);
        float  best = -80;
        if (i1 <= i0)
            i1 = i0 + 1;
        for (i = i0; i < i1 && i < n; i++) {
            float v = g_value_get_float(gst_value_list_get_value(mags, i));
            if (v > best)
                best = v;
        }
        p->spec_out[b] = best;
    }
    p->spec_cb(p->spec_out, PLAYER_BARS, p->spec_data);
}

static gboolean
on_bus(GstBus *bus, GstMessage *m, gpointer data)
{
    Player *p = data;

    switch (GST_MESSAGE_TYPE(m)) {
    case GST_MESSAGE_ERROR: {
        GError *err = NULL;
        char   *dbg = NULL;
        gst_message_parse_error(m, &err, &dbg);
        g_debug("GStreamer: %s (%s)", err->message, dbg ? dbg : "");
        failure(p, NULL, err);
        g_error_free(err);
        g_free(dbg);
        break;
    }
    case GST_MESSAGE_EOS:
        failure(p, _("The station stopped sending."), NULL);
        break;
    case GST_MESSAGE_TAG: {
        GstTagList *tags = NULL;
        gst_message_parse_tag(m, &tags);
        on_tags(p, tags);
        gst_tag_list_unref(tags);
        break;
    }
    case GST_MESSAGE_BUFFERING: {
        int pct;
        gst_message_parse_buffering(m, &pct);
        if (!p->want || p->state == PS_WAITING || p->state == PS_FAILED)
            break;
        p->buffer = pct;
        if (pct < 100) {
            if (p->state != PS_BUFFERING) {
                gst_element_set_state(p->pb, GST_STATE_PAUSED);
                set_state(p, PS_BUFFERING);
            } else {
                changed(p);
            }
        } else {
            gst_element_set_state(p->pb, GST_STATE_PLAYING);
        }
        break;
    }
    case GST_MESSAGE_STATE_CHANGED:
        if (GST_MESSAGE_SRC(m) == GST_OBJECT(p->pb) && p->want) {
            GstState old, now;
            gst_message_parse_state_changed(m, &old, &now, NULL);
            if (now == GST_STATE_PLAYING && p->state != PS_PLAYING) {
                g_atomic_int_set(&p->last_data, (gint)now_s());
                if (!p->got_audio)
                    p->playing_since = now_s();
                p->got_audio = TRUE;
                set_str(&p->error, NULL);
                set_state(p, PS_PLAYING);
            }
        }
        break;
    case GST_MESSAGE_ELEMENT:
        if (p->spec && GST_MESSAGE_SRC(m) == GST_OBJECT(p->spec)) {
            on_spectrum(p, gst_message_get_structure(m));
            break;
        }
        if (gst_is_missing_plugin_message(m)) {
            char *detail = gst_missing_plugin_message_get_installer_detail(m);
            char *desc = gst_missing_plugin_message_get_description(m);
            g_free(p->missing);
            p->missing = missing_hint(detail, desc);
            g_free(detail);
            g_free(desc);
        }
        break;
    default:
        break;
    }
    return TRUE;
}

/* ---- conectar, reconectar ------------------------------------------- */

static void
start(Player *p, guint i)
{
    const char *uri;

    pipeline_stop(p);
    if (!p->cands || i >= p->cands->len)
        return;
    p->cand = i;
    p->got_audio = FALSE;
    g_free(p->missing);
    p->missing = NULL;
    uri = g_ptr_array_index(p->cands, i);
    g_object_set(p->pb, "uri", uri, NULL);
    g_atomic_int_set(&p->last_data, (gint)now_s());
    set_state(p, PS_CONNECTING);
    if (gst_element_set_state(p->pb, GST_STATE_PLAYING) == GST_STATE_CHANGE_FAILURE &&
        p->state == PS_CONNECTING)
        failure(p, _("GStreamer could not start (is there a sound card?)."), NULL);
}

static void
schedule_retry(Player *p)
{
    int d;

    p->attempt++;
    if (p->attempt > MAX_ATTEMPTS) {
        p->want = FALSE;
        set_state(p, PS_FAILED);
        return;
    }
    d = retry_delays[MIN(p->attempt - 1, (int)G_N_ELEMENTS(retry_delays) - 1)];
    p->retry_at = now_s() + d;
    set_state(p, PS_WAITING);
}

typedef struct {
    Player  *p;
    guint    gen;
    gboolean probe;   /* se pide una dirección que falló, a ver si era una lista */
    char    *url;
} FetchCtx;

static void
set_cands_from(Player *p, Playlist *pl, const char *url)
{
    guint i;

    if (p->cands)
        g_ptr_array_unref(p->cands);
    p->cands = g_ptr_array_new_with_free_func(g_free);
    if (pl && pl->hls) {                 /* HLS: GStreamer lo lee directo */
        g_ptr_array_add(p->cands, g_strdup(url));
        p->from_list = FALSE;
        return;
    }
    for (i = 0; pl && i < pl->entries->len; i++) {
        PlEntry *e = g_ptr_array_index(pl->entries, i);
        g_ptr_array_add(p->cands, g_strdup(e->uri));
    }
    p->from_list = TRUE;
    if (pl && pl->title && !p->station)
        set_str(&p->station, pl->title);
    else if (pl && pl->entries->len && !p->station)
        set_str(&p->station, ((PlEntry *)g_ptr_array_index(pl->entries, 0))->title);
}

static void
on_fetched(const char *data, gsize len, const char *ctype, const char *error, gpointer user)
{
    FetchCtx *c = user;
    Player   *p = c->p;
    Playlist *pl = NULL;
    PlKind    kind;

    if (c->gen != p->gen || !p->want)
        goto out;
    if (error) {
        char *t = g_strdup_printf(_("Could not get the station list: %s"), error);
        failure(p, t, NULL);
        g_free(t);
        goto out;
    }
    kind = playlist_sniff(data, len, ctype);
    if (kind == PL_NONE && !c->probe)
        kind = playlist_kind_from_name(c->url);
    if (kind != PL_NONE)
        pl = playlist_parse(data, len, kind, c->url);
    if (pl && (pl->hls || pl->entries->len)) {
        set_cands_from(p, pl, c->url);
        start(p, 0);
    } else if (c->probe) {
        /* no era una lista: el error de antes vale */
        failure(p, NULL, NULL);
    } else if (ctype && (g_str_has_prefix(ctype, "audio/") || g_str_has_prefix(ctype, "application/ogg"))) {
        /* tenía nombre de lista pero es el sonido mismo */
        set_cands_from(p, NULL, NULL);
        g_ptr_array_add(p->cands, g_strdup(c->url));
        p->from_list = FALSE;
        start(p, 0);
    } else {
        failure(p, _("The station list has no addresses."), NULL);
    }
    playlist_free(pl);
out:
    g_free(c->url);
    g_free(c);
}

static void
fetch_list(Player *p, const char *url, gboolean probe)
{
    FetchCtx *c = g_new0(FetchCtx, 1);

    c->p = p;
    c->gen = ++p->gen;
    c->probe = probe;
    c->url = g_strdup(url);
    set_state(p, PS_RESOLVING);
    fetch_url(url, probe ? PROBE_MAX : PLAYLIST_MAX, on_fetched, c);
}

/* Lo que eligió el usuario → direcciones para probar */
static void
resolve(Player *p)
{
    const char *loc = p->location;
    PlKind      kind = playlist_kind_from_name(loc);
    char       *path = NULL;

    pipeline_stop(p);
    p->gen++;
    p->probed = FALSE;
    if (uri_is_remote(loc)) {
        if (kind != PL_NONE && !(kind == PL_M3U && strstr(loc, ".m3u8"))) {
            fetch_list(p, loc, FALSE);
            return;
        }
        set_cands_from(p, NULL, NULL);
        g_ptr_array_add(p->cands, g_strdup(loc));
        p->from_list = FALSE;
        start(p, 0);
        return;
    }
    /* un archivo local (ruta o file://) o una dirección de otro tipo */
    if (g_str_has_prefix(loc, "file://")) {
        path = g_filename_from_uri(loc, NULL, NULL);
    } else {
        char *scheme = g_uri_parse_scheme(loc);
        if (!scheme)
            path = g_strdup(loc);
        g_free(scheme);
    }
    set_cands_from(p, NULL, NULL);
    if (path && kind != PL_NONE) {
        GError   *err = NULL;
        Playlist *pl = playlist_load_file(path, &err);
        if (!pl || !(pl->hls || pl->entries->len)) {
            p->want = FALSE;
            set_str(&p->error, err ? err->message : _("The station list has no addresses."));
            g_clear_error(&err);
            playlist_free(pl);
            g_free(path);
            set_state(p, PS_FAILED);
            return;
        }
        set_cands_from(p, pl, path);
        if (pl->hls) {
            g_ptr_array_set_size(p->cands, 0);
            g_ptr_array_add(p->cands, g_filename_to_uri(path, NULL, NULL));
        }
        p->from_list = FALSE;   /* local: no hace falta volver a leerla */
        playlist_free(pl);
    } else if (path) {
        g_ptr_array_add(p->cands, g_filename_to_uri(path, NULL, NULL));
    } else {
        g_ptr_array_add(p->cands, g_strdup(loc));
    }
    g_free(path);
    start(p, 0);
}

static gboolean
stream_error(GError *err)
{
    return err && err->domain == GST_STREAM_ERROR &&
           (err->code == GST_STREAM_ERROR_TYPE_NOT_FOUND || err->code == GST_STREAM_ERROR_WRONG_TYPE ||
            err->code == GST_STREAM_ERROR_CODEC_NOT_FOUND || err->code == GST_STREAM_ERROR_DECODE ||
            err->code == GST_STREAM_ERROR_DEMUX || err->code == GST_STREAM_ERROR_FAILED);
}

/* Se cortó o no se pudo conectar: probar otra dirección, o esperar y
 * volver a intentar. what o err dicen qué pasó (si los dos son NULL,
 * queda el error anterior). */
static void
failure(Player *p, const char *what, GError *err)
{
    const char *cur;

    pipeline_stop(p);
    if (!p->want)
        return;
    if (what || err) {
        if (err && what) {
            char *t = g_strdup_printf("%s %s", what, err->message);
            set_str(&p->error, t);
            g_free(t);
        } else {
            set_str(&p->error, what ? what : err->message);
        }
    }
    cur = p->cands && p->cand < p->cands->len ? g_ptr_array_index(p->cands, p->cand) : NULL;

    if (!p->got_audio) {
        /* ¿era una lista sin extensión (o con un tipo raro)? */
        if (cur && !p->probed && uri_is_remote(cur) &&
            (stream_error(err) || (p->missing && strstr(p->missing, "text/")))) {
            p->probed = TRUE;
            fetch_list(p, cur, TRUE);
            return;
        }
        if (p->cands && p->cand + 1 < p->cands->len) {   /* el servidor de repuesto */
            start(p, p->cand + 1);
            return;
        }
        if (p->missing) {                                  /* reintentar no sirve */
            p->want = FALSE;
            set_state(p, PS_FAILED);
            return;
        }
    }
    schedule_retry(p);
}

static gboolean
on_tick(gpointer data)
{
    Player *p = data;
    gint64  now = now_s();

    if (!p->want)
        return TRUE;
    switch (p->state) {
    case PS_PLAYING:
        if (now - g_atomic_int_get(&p->last_data) > SILENCE_SECS)
            failure(p, _("No sound arrived for 20 seconds."), NULL);
        else if (p->attempt && now - p->playing_since > STEADY_SECS)
            p->attempt = 0;
        break;
    case PS_CONNECTING:
        if (now - p->state_since > CONNECT_SECS)
            failure(p, _("The station does not answer."), NULL);
        break;
    case PS_BUFFERING:
        if (now - p->state_since > BUFFER_SECS)
            failure(p, _("The station sends too slowly."), NULL);
        break;
    case PS_WAITING:
        if (now >= p->retry_at) {
            if (p->from_list && p->attempt % 3 == 0)
                resolve(p);                       /* la lista pudo cambiar */
            else
                start(p, p->got_audio ? p->cand : 0);
        } else {
            changed(p);                           /* la cuenta regresiva */
        }
        break;
    default:
        break;
    }
    return TRUE;
}

/* ---- interfaz pública ------------------------------------------------ */

/* identity ! audioconvert ! equalizer-10bands ! audioconvert ! spectrum !
 * audioconvert, en un bin. Lo que no esté instalado se saltea. */
static GstElement *
filter_new(Player *p)
{
    GstElement *bin = gst_bin_new("filtro"), *id, *prev, *e;
    const char *chain[] = { "audioconvert", "equalizer-10bands", "audioconvert", "spectrum",
                            "audioconvert", NULL };
    GstPad     *pad;
    int         i;

    id = gst_element_factory_make("identity", NULL);
    if (!id) {
        gst_object_unref(bin);
        return NULL;
    }
    gst_bin_add(GST_BIN(bin), id);
    pad = gst_element_get_static_pad(id, "src");
    gst_pad_add_probe(pad, GST_PAD_PROBE_TYPE_BUFFER, on_buffer, p, NULL);
    gst_object_unref(pad);
    prev = id;
    for (i = 0; chain[i]; i++) {
        e = gst_element_factory_make(chain[i], NULL);
        if (!e)
            continue;
        gst_bin_add(GST_BIN(bin), e);
        if (!gst_element_link(prev, e)) {
            gst_bin_remove(GST_BIN(bin), e);
            continue;
        }
        if (g_str_equal(chain[i], "equalizer-10bands"))
            p->eq = e;
        else if (g_str_equal(chain[i], "spectrum")) {
            p->spec = e;
            g_object_set(e, "bands", 512, "threshold", -80, "interval", (guint64)50 * GST_MSECOND,
                         "post-messages", FALSE, "message-magnitude", TRUE, NULL);
        }
        prev = e;
    }
    pad = gst_element_get_static_pad(id, "sink");
    gst_element_add_pad(bin, gst_ghost_pad_new("sink", pad));
    gst_object_unref(pad);
    pad = gst_element_get_static_pad(prev, "src");
    gst_element_add_pad(bin, gst_ghost_pad_new("src", pad));
    gst_object_unref(pad);
    return bin;
}

Player *
player_new(PlayerNotify notify, gpointer data)
{
    Player *p = g_new0(Player, 1);
    GstBus *bus;

    p->notify = notify;
    p->data = data;
    p->volume = 1;
    p->pb = gst_element_factory_make("playbin", "player");
    if (!p->pb) {
        g_printerr("BatRadio: GStreamer has no playbin (gst-plugins-base)\n");
        exit(1);
    }
    /* sin video ni subtítulos: solo el sonido (menos memoria) */
    {
        GFlagsClass *fc = g_type_class_ref(g_type_from_name("GstPlayFlags"));
        guint        flags = 0;
        GFlagsValue *v;
        g_object_get(p->pb, "flags", &flags, NULL);
        if (fc && (v = g_flags_get_value_by_nick(fc, "video")))
            flags &= ~v->value;
        if (fc && (v = g_flags_get_value_by_nick(fc, "text")))
            flags &= ~v->value;
        if (fc && (v = g_flags_get_value_by_nick(fc, "vis")))
            flags &= ~v->value;
        if (fc)
            g_type_class_unref(fc);
        g_object_set(p->pb, "flags", flags, NULL);
    }
    p->filter = filter_new(p);
    if (p->filter)
        g_object_set(p->pb, "audio-filter", p->filter, NULL);
    /* para probar sin placa de sonido: BATRADIO_AUDIO_SINK=fakesink */
    if (g_getenv("BATRADIO_AUDIO_SINK")) {
        GstElement *sink = gst_parse_bin_from_description(g_getenv("BATRADIO_AUDIO_SINK"), TRUE, NULL);
        if (sink)
            g_object_set(p->pb, "audio-sink", sink, NULL);
    }
    g_signal_connect(p->pb, "source-setup", G_CALLBACK(on_source_setup), p);
    g_signal_connect(p->pb, "audio-tags-changed", G_CALLBACK(on_audio_tags), p);
    bus = gst_element_get_bus(p->pb);
    gst_bus_add_watch(bus, on_bus, p);
    gst_object_unref(bus);
    p->tick_id = g_timeout_add_seconds(1, on_tick, p);
    return p;
}

void
player_free(Player *p)
{
    pipeline_stop(p);
    g_source_remove(p->tick_id);
    gst_object_unref(p->pb);
    if (p->cands)
        g_ptr_array_unref(p->cands);
    clear_meta(p);
    g_free(p->location);
    g_free(p->error);
    g_free(p->missing);
    g_free(p);
}

void
player_open(Player *p, const char *location)
{
    p->want = FALSE;
    p->gen++;
    pipeline_stop(p);
    g_free(p->location);
    p->location = g_strdup(location);
    if (p->cands)
        g_ptr_array_unref(p->cands);
    p->cands = NULL;
    clear_meta(p);
    set_str(&p->error, NULL);
    g_free(p->missing);
    p->missing = NULL;
    p->attempt = 0;
    set_state(p, PS_STOPPED);
}

void
player_play(Player *p)
{
    if (!p->location)
        return;
    p->want = TRUE;
    p->attempt = 0;
    set_str(&p->error, NULL);
    g_free(p->missing);
    p->missing = NULL;
    resolve(p);
}

void
player_stop(Player *p)
{
    p->want = FALSE;
    p->gen++;
    pipeline_stop(p);
    set_str(&p->title, NULL);
    set_str(&p->title_tag, NULL);
    set_str(&p->artist_tag, NULL);
    p->bitrate = 0;
    set_state(p, PS_STOPPED);
}

void
player_set_volume(Player *p, double vol)
{
    p->volume = CLAMP(vol, 0, 1);
    /* cúbico, como el oído: la mitad de la barra suena a la mitad */
    g_object_set(p->pb, "volume", p->volume * p->volume * p->volume, NULL);
}

void
player_set_mute(Player *p, gboolean mute)
{
    p->mute = mute;
    g_object_set(p->pb, "mute", mute, NULL);
}

gboolean
player_has_eq(Player *p)
{
    return p->eq != NULL;
}

gboolean
player_has_spectrum(Player *p)
{
    return p->spec != NULL;
}

void
player_set_eq_band(Player *p, int band, double db)
{
    char name[8];

    if (!p->eq || band < 0 || band > 9)
        return;
    g_snprintf(name, sizeof name, "band%d", band);
    g_object_set(p->eq, name, CLAMP(db, -24, 12), NULL);
}

void
player_set_spectrum(Player *p, PlayerSpectrum cb, gpointer data)
{
    p->spec_cb = cb;
    p->spec_data = data;
    if (p->spec)
        g_object_set(p->spec, "post-messages", cb != NULL, NULL);   /* apagado, no gasta */
}

const char *
player_stream_uri(Player *p)
{
    if (p->state != PS_PLAYING && p->state != PS_BUFFERING)
        return NULL;
    return p->cands && p->cand < p->cands->len ? g_ptr_array_index(p->cands, p->cand) : NULL;
}

const char *player_location(Player *p) { return p->location; }
PlayerState player_state(Player *p)    { return p->state; }
gboolean    player_active(Player *p)   { return p->want; }
int         player_buffer(Player *p)   { return p->buffer; }
int         player_attempt(Player *p)  { return p->attempt; }
const char *player_title(Player *p)    { return p->title; }
const char *player_station(Player *p)  { return p->station; }
const char *player_genre(Player *p)    { return p->genre; }
const char *player_homepage(Player *p) { return p->homepage; }
const char *player_codec(Player *p)    { return p->codec; }
guint       player_bitrate(Player *p)  { return p->nominal ? p->nominal : p->bitrate; }
const char *player_error(Player *p)    { return p->error; }
const char *player_missing(Player *p)  { return p->missing; }

int
player_retry_in(Player *p)
{
    return p->state == PS_WAITING ? (int)MAX(0, p->retry_at - now_s()) : 0;
}
