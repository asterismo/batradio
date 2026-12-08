/* record.c - grabar lo que suena, tal cual llega (sin recodificar)
 *
 * Copyright (C) 2026 Santiago Roland Alvarez (@asterismo)
 * Licencia: GNU GPL v3 o posterior. Ver COPYING.
 *
 * Se abre una segunda conexión a la misma dirección del sonido, con
 * libcurl y en un hilo aparte, y lo que llega se escribe directo al
 * archivo: el MP3 queda MP3 y el AAC, AAC, sin perder calidad ni gastar
 * procesador. Como no se piden los títulos (ICY), el archivo es sonido
 * limpio. Si la conexión se corta, vuelve a conectar y sigue en el mismo
 * archivo (hasta 5 veces seguidas). Los .m3u8 de HLS todavía no.
 *
 * Los archivos van en ~/Música/BatRadio (la carpeta de música del
 * escritorio), con el nombre de la radio, la fecha y la hora.
 */
#include <string.h>
#include <stdio.h>
#include <glib/gstdio.h>
#include <curl/curl.h>
#include "batradio.h"

static GThread  *thread;
static GMutex    lock;
static gint      stop_flag;
static gboolean  active;
static char     *rec_uri, *rec_station, *rec_base, *rec_path, *rec_error, *rec_codec;
static FILE     *out;
static gint64    bytes, started;
static RecordDone done_cb;
static gpointer  done_data;

const char *
record_dir(void)
{
    static char *dir;
    if (!dir) {
        const char *music = g_get_user_special_dir(G_USER_DIRECTORY_MUSIC);
        dir = g_build_filename(music ? music : g_get_home_dir(), BAT_NAME, NULL);
    }
    return dir;
}

/* la extensión según lo que dice el servidor, o el códec que vio GStreamer */
static const char *
extension(const char *ctype, const char *codec)
{
    char *c = g_ascii_strdown(ctype ? ctype : "", -1), *k = g_ascii_strdown(codec ? codec : "", -1);
    const char *e = "mp3";

    if (strstr(c, "aac") || strstr(c, "mp4") || (!*c && strstr(k, "aac")))
        e = "aac";
    else if (strstr(c, "opus") || (!*c && strstr(k, "opus")))
        e = "opus";
    else if (strstr(c, "ogg") || (!*c && strstr(k, "vorbis")))
        e = "ogg";
    else if (strstr(c, "flac") || (!*c && strstr(k, "flac")))
        e = "flac";
    g_free(c);
    g_free(k);
    return e;
}

static char *
safe_name(const char *s)
{
    char *r = g_strdup(s && *s ? s : BAT_NAME), *p;
    for (p = r; *p; p++)
        if (strchr("/\\:*?\"<>|", *p))
            *p = '-';
    return g_strstrip(r);
}

static gboolean
notify_done(gpointer data)
{
    if (thread) {
        g_thread_join(thread);
        thread = NULL;
    }
    active = FALSE;
    if (done_cb)
        done_cb(done_data);
    return FALSE;
}

static size_t
on_data(char *ptr, size_t size, size_t n, void *data)
{
    CURL  *c = data;
    size_t len = size * n;

    if (g_atomic_int_get(&stop_flag))
        return 0;
    g_mutex_lock(&lock);
    if (!out) {   /* el archivo, recién cuando se sabe qué llega */
        char *ct = NULL, *name;
        curl_easy_getinfo(c, CURLINFO_CONTENT_TYPE, &ct);
        if (ct && (strstr(ct, "mpegurl") || strstr(ct, "text/"))) {
            rec_error = g_strdup(_("This station sends a list (HLS), which cannot be recorded yet."));
            g_mutex_unlock(&lock);
            return 0;
        }
        name = g_strdup_printf("%s.%s", rec_base, extension(ct, rec_codec));
        rec_path = g_build_filename(record_dir(), name, NULL);
        g_free(name);
        g_mkdir_with_parents(record_dir(), 0755);
        out = g_fopen(rec_path, "ab");
        if (!out) {
            rec_error = g_strdup_printf(_("Could not create %s"), rec_path);
            g_mutex_unlock(&lock);
            return 0;
        }
    }
    if (fwrite(ptr, 1, len, out) != len) {
        rec_error = g_strdup(_("The disk is full, or the file cannot be written."));
        g_mutex_unlock(&lock);
        return 0;
    }
    bytes += len;
    g_mutex_unlock(&lock);
    return len;
}

static int
on_progress(void *data, curl_off_t a, curl_off_t b, curl_off_t c, curl_off_t d)
{
    return g_atomic_int_get(&stop_flag);   /* distinto de 0: se corta */
}

static gpointer
run(gpointer data)
{
    int fails = 0;

    while (!g_atomic_int_get(&stop_flag) && fails < 5) {
        CURL    *c = curl_easy_init();
        char     errbuf[CURL_ERROR_SIZE] = "";
        CURLcode rc;
        gint64   before;

        if (!c)
            break;
        curl_easy_setopt(c, CURLOPT_URL, rec_uri);
        curl_easy_setopt(c, CURLOPT_USERAGENT, BAT_USER_AGENT);
        curl_easy_setopt(c, CURLOPT_FOLLOWLOCATION, 1L);
        curl_easy_setopt(c, CURLOPT_MAXREDIRS, 5L);
        curl_easy_setopt(c, CURLOPT_NOSIGNAL, 1L);
        curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT, 15L);
        curl_easy_setopt(c, CURLOPT_LOW_SPEED_LIMIT, 1L);    /* 30 s sin nada: se cortó */
        curl_easy_setopt(c, CURLOPT_LOW_SPEED_TIME, 30L);
        curl_easy_setopt(c, CURLOPT_FAILONERROR, 1L);
#if LIBCURL_VERSION_NUM >= 0x074000
        curl_easy_setopt(c, CURLOPT_HTTP09_ALLOWED, 1L);
#endif
        curl_easy_setopt(c, CURLOPT_ERRORBUFFER, errbuf);
        curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, on_data);
        curl_easy_setopt(c, CURLOPT_WRITEDATA, c);
        curl_easy_setopt(c, CURLOPT_NOPROGRESS, 0L);
        curl_easy_setopt(c, CURLOPT_XFERINFOFUNCTION, on_progress);
        g_mutex_lock(&lock);
        before = bytes;
        g_mutex_unlock(&lock);
        rc = curl_easy_perform(c);
        curl_easy_cleanup(c);
        g_mutex_lock(&lock);
        if (rec_error) {             /* un error nuestro: no tiene arreglo */
            g_mutex_unlock(&lock);
            break;
        }
        if (bytes > before)
            fails = 0;
        else
            fails++;
        if (!g_atomic_int_get(&stop_flag) && rc != CURLE_OK && fails >= 5) {
            g_free(rec_error);
            rec_error = g_strdup_printf(_("Recording stopped: %s"), *errbuf ? errbuf : curl_easy_strerror(rc));
        }
        g_mutex_unlock(&lock);
        if (!g_atomic_int_get(&stop_flag) && fails < 5)
            g_usleep(2 * G_USEC_PER_SEC);
    }
    g_mutex_lock(&lock);
    if (out) {
        fclose(out);
        out = NULL;
    }
    g_mutex_unlock(&lock);
    if (!g_atomic_int_get(&stop_flag))   /* terminó sola: avisar */
        g_idle_add(notify_done, NULL);
    return NULL;
}

gboolean
record_start(const char *uri, const char *station, const char *codec, RecordDone done,
             gpointer data, GError **err)
{
    GDateTime *now;
    char      *when, *st;

    if (active)
        return TRUE;
    if (!uri_is_remote(uri)) {
        g_set_error_literal(err, G_FILE_ERROR, G_FILE_ERROR_INVAL,
                            _("Only internet stations can be recorded."));
        return FALSE;
    }
    if (strstr(uri, ".m3u8")) {
        g_set_error_literal(err, G_FILE_ERROR, G_FILE_ERROR_INVAL,
                            _("This station sends a list (HLS), which cannot be recorded yet."));
        return FALSE;
    }
    g_free(rec_uri);
    g_free(rec_base);
    g_free(rec_path);
    g_free(rec_error);
    g_free(rec_station);
    g_free(rec_codec);
    rec_uri = g_strdup(uri);
    rec_station = g_strdup(station);
    rec_codec = g_strdup(codec);
    rec_path = rec_error = NULL;
    now = g_date_time_new_now_local();
    when = g_date_time_format(now, "%Y-%m-%d %H.%M");
    g_date_time_unref(now);
    st = safe_name(station);
    rec_base = g_strdup_printf("%s - %s", st, when);
    g_free(st);
    g_free(when);
    bytes = 0;
    started = g_get_monotonic_time();
    g_atomic_int_set(&stop_flag, 0);
    done_cb = done;
    done_data = data;
    active = TRUE;
    thread = g_thread_new("record", run, NULL);
    return TRUE;
}

void
record_stop(void)
{
    if (!active)
        return;
    g_atomic_int_set(&stop_flag, 1);
    if (thread) {
        g_thread_join(thread);   /* corta enseguida: curl pregunta cada segundo */
        thread = NULL;
    }
    active = FALSE;
}

gboolean
record_active(void)
{
    return active;
}

/* lo grabado hasta ahora: segundos, bytes y el archivo (NULL si todavía no llegó nada) */
void
record_status(int *secs, gint64 *size, char **path, char **error)
{
    g_mutex_lock(&lock);
    if (secs)
        *secs = (int)((g_get_monotonic_time() - started) / G_USEC_PER_SEC);
    if (size)
        *size = bytes;
    if (path)
        *path = g_strdup(rec_path);
    if (error)
        *error = g_strdup(rec_error);
    g_mutex_unlock(&lock);
}
