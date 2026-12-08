/* fetch.c - bajar algo por HTTP con libcurl, en un hilo aparte
 *
 * Copyright (C) 2026 Santiago Roland Alvarez (@asterismo)
 * Licencia: GNU GPL v3 o posterior. Ver COPYING.
 *
 * Cada pedido corre en su propio hilo, así la ventana nunca espera a la
 * red; el resultado vuelve al hilo principal con g_idle_add. Se usa
 * libcurl y no libsoup: en Debian/Ubuntu nuevos GStreamer carga libsoup 3
 * por su cuenta, y si el programa trajera libsoup 2 el proceso aborta.
 */
#include <string.h>
#include <curl/curl.h>
#include "batradio.h"

typedef struct {
    char      *url;
    gsize      max;
    FetchDone  done;
    gpointer   user;
    GByteArray *buf;
    char      *ctype;
    char      *error;
} Job;

void
fetch_init(void)
{
    curl_global_init(CURL_GLOBAL_DEFAULT);   /* antes de cualquier hilo */
}

static size_t
on_data(char *ptr, size_t size, size_t n, void *data)
{
    Job   *j = data;
    size_t len = size * n;

    if (j->buf->len + len >= j->max) {      /* basta: se corta acá */
        g_byte_array_append(j->buf, (guint8 *)ptr, j->max - j->buf->len);
        return 0;
    }
    g_byte_array_append(j->buf, (guint8 *)ptr, len);
    return len;
}

static gboolean
deliver(gpointer data)
{
    Job *j = data;

    if (j->error)
        j->done(NULL, 0, NULL, j->error, j->user);
    else
        j->done((const char *)j->buf->data, j->buf->len, j->ctype, NULL, j->user);
    g_byte_array_unref(j->buf);
    g_free(j->url);
    g_free(j->ctype);
    g_free(j->error);
    g_free(j);
    return FALSE;
}

static gpointer
run(gpointer data)
{
    Job      *j = data;
    CURL     *c = curl_easy_init();
    char      errbuf[CURL_ERROR_SIZE] = "";
    CURLcode  rc;
    char     *ct = NULL;

    if (!c) {
        j->error = g_strdup("curl_easy_init");
        g_idle_add(deliver, j);
        return NULL;
    }
    curl_easy_setopt(c, CURLOPT_URL, j->url);
    curl_easy_setopt(c, CURLOPT_USERAGENT, BAT_USER_AGENT);
    curl_easy_setopt(c, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(c, CURLOPT_MAXREDIRS, 5L);
#if LIBCURL_VERSION_NUM >= 0x075500   /* 7.85: Slackware 15.0 trae la 7.81 */
    curl_easy_setopt(c, CURLOPT_PROTOCOLS_STR, "http,https");
    curl_easy_setopt(c, CURLOPT_REDIR_PROTOCOLS_STR, "http,https");
#else
    curl_easy_setopt(c, CURLOPT_PROTOCOLS, (long)(CURLPROTO_HTTP | CURLPROTO_HTTPS));
    curl_easy_setopt(c, CURLOPT_REDIR_PROTOCOLS, (long)(CURLPROTO_HTTP | CURLPROTO_HTTPS));
#endif
    curl_easy_setopt(c, CURLOPT_NOSIGNAL, 1L);          /* en hilos */
    curl_easy_setopt(c, CURLOPT_CONNECTTIMEOUT, 10L);
    curl_easy_setopt(c, CURLOPT_TIMEOUT, 20L);
    curl_easy_setopt(c, CURLOPT_FAILONERROR, 1L);       /* 404 y compañía: error */
    curl_easy_setopt(c, CURLOPT_ACCEPT_ENCODING, "");   /* gzip, si el servidor quiere */
#if LIBCURL_VERSION_NUM >= 0x074000
    curl_easy_setopt(c, CURLOPT_HTTP09_ALLOWED, 1L);    /* «ICY 200 OK» de SHOUTcast viejos */
#endif
    curl_easy_setopt(c, CURLOPT_ERRORBUFFER, errbuf);
    curl_easy_setopt(c, CURLOPT_WRITEFUNCTION, on_data);
    curl_easy_setopt(c, CURLOPT_WRITEDATA, j);

    rc = curl_easy_perform(c);
    if (rc == CURLE_WRITE_ERROR && j->buf->len >= j->max)
        rc = CURLE_OK;                                  /* lo cortamos nosotros */
    if (rc != CURLE_OK)
        j->error = g_strdup(*errbuf ? errbuf : curl_easy_strerror(rc));
    if (curl_easy_getinfo(c, CURLINFO_CONTENT_TYPE, &ct) == CURLE_OK && ct)
        j->ctype = g_ascii_strdown(ct, -1);
    curl_easy_cleanup(c);
    g_idle_add(deliver, j);
    return NULL;
}

void
fetch_url(const char *url, gsize max_bytes, FetchDone done, gpointer user)
{
    Job *j = g_new0(Job, 1);

    j->url = g_strdup(url);
    j->max = max_bytes;
    j->done = done;
    j->user = user;
    j->buf = g_byte_array_new();
    g_thread_unref(g_thread_new("fetch", run, j));
}
