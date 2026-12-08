/* batradio.h - BatRadio: reproductor de radio por internet liviano en GTK2
 *
 * Copyright (C) 2026 Santiago Roland Alvarez (@asterismo)
 * Licencia: GNU GPL v3 o posterior. Ver COPYING.
 */
#ifndef BATRADIO_H
#define BATRADIO_H

#include <gtk/gtk.h>
#include <gdk/gdkkeysyms.h>
#include <glib/gi18n.h>
#include <gst/gst.h>

#define BAT_NAME    "BatRadio"
#define BAT_APP     "batradio"
#ifndef BAT_VERSION
#define BAT_VERSION "0.1.0"
#endif
#define BAT_USER_AGENT BAT_NAME "/" BAT_VERSION

#ifndef DATADIR
#define DATADIR "/usr/local/share"
#endif
#ifndef PKGDATADIR
#define PKGDATADIR DATADIR "/" BAT_APP
#endif

/* ---- bajar algo por HTTP en un hilo aparte (fetch.c, con libcurl) ---- */

/* data es NULL si hubo un error (y error dice cuál). Se llama en el hilo
 * principal. Si se llegó a max_bytes se corta ahí, sin error. */
typedef void (*FetchDone)(const char *data, gsize len, const char *content_type,
                          const char *error, gpointer user);

void fetch_init(void);
void fetch_url(const char *url, gsize max_bytes, FetchDone done, gpointer user);

/* ---- listas de reproducción .m3u, .pls y .xspf (playlist.c) --------- */

typedef enum { PL_NONE, PL_M3U, PL_PLS, PL_XSPF } PlKind;

typedef struct {
    char *uri;
    char *title;      /* NULL si no tiene */
    char *genre;      /* el group-title de las .m3u; NULL si no tiene */
} PlEntry;

typedef struct {
    char      *title;     /* el de la lista entera, si tiene */
    GPtrArray *entries;   /* PlEntry* */
    gboolean   hls;       /* es un .m3u8 de HLS: se le pasa entero a GStreamer */
} Playlist;

PlKind    playlist_kind_from_name(const char *name);
PlKind    playlist_sniff(const char *data, gsize len, const char *content_type);
Playlist *playlist_parse(const char *data, gsize len, PlKind kind, const char *base);
Playlist *playlist_load_file(const char *path, GError **err);
void      playlist_free(Playlist *pl);
char     *playlist_resolve(const char *ref, const char *base);  /* dirección relativa → completa */
gboolean  uri_is_remote(const char *s);                          /* http:// o https:// */
char     *uri_host(const char *uri);                             /* «radio.ejemplo.com» */

/* ---- el reproductor (player.c, GStreamer playbin) ------------------- */

typedef enum {
    PS_STOPPED,     /* parada (o nunca empezó) */
    PS_RESOLVING,   /* bajando la lista .pls/.m3u para saber la dirección */
    PS_CONNECTING,
    PS_BUFFERING,
    PS_PLAYING,
    PS_WAITING,     /* se cortó: espera para volver a conectar */
    PS_FAILED       /* no se pudo (ver player_error/player_missing) */
} PlayerState;

typedef struct Player Player;
typedef void (*PlayerNotify)(Player *p, gpointer data);

Player     *player_new(PlayerNotify notify, gpointer data);
void        player_free(Player *p);
void        player_open(Player *p, const char *location);  /* no empieza a sonar */
void        player_play(Player *p);
void        player_stop(Player *p);
void        player_set_volume(Player *p, double vol);       /* 0 a 1 */
void        player_set_mute(Player *p, gboolean mute);
const char *player_location(Player *p);
PlayerState player_state(Player *p);
gboolean    player_active(Player *p);    /* quiere sonar (no está parada ni falló) */
int         player_buffer(Player *p);    /* % cargado (en PS_BUFFERING) */
int         player_retry_in(Player *p);  /* segundos que faltan (en PS_WAITING) */
int         player_attempt(Player *p);   /* intento de reconexión */
const char *player_title(Player *p);     /* el tema que suena (ICY), o NULL */
const char *player_station(Player *p);   /* el nombre que da la radio o la lista */
const char *player_genre(Player *p);
const char *player_homepage(Player *p);
const char *player_codec(Player *p);
guint       player_bitrate(Player *p);   /* bits por segundo; 0 si no se sabe */
const char *player_error(Player *p);
const char *player_missing(Player *p);   /* qué plugin de GStreamer falta y cómo instalarlo */

/* ---- la lista de radios (stations.c) -------------------------------- */

enum {
    ST_ICON,     /* char*: ícono de estado (sonando, conectando…) o NULL */
    ST_NAME,
    ST_GENRE,
    ST_URI,
    ST_AUTO,     /* gboolean: el nombre es provisorio (el host), se cambia por el
                    que da la radio */
    ST_N
};

GtkListStore *stations_load(void);
gboolean      stations_save(GtkListStore *store);
void          stations_append(GtkListStore *store, GtkTreeIter *it, const char *name,
                              const char *genre, const char *uri, gboolean autoname);
gboolean      stations_find(GtkListStore *store, const char *uri, GtkTreeIter *it);

/* ---- preferencias (prefs.c, ~/.config/batradio/batradio.conf) ------- */

typedef struct {
    int      width, height;
    double   volume;        /* 0 a 1 */
    gboolean mute;
    char    *last_uri;      /* la última radio que sonó */
    char    *last_dir;      /* la última carpeta de Abrir */
} BatPrefs;

extern BatPrefs prefs;
void  prefs_load(void);
void  prefs_save(void);
char *prefs_path(const char *name);   /* ~/.config/batradio/NAME */

/* ---- ventana (window.c) y atajos (shortcuts.c) ---------------------- */

void bat_window_new(void);
void bat_open(const char *location, gboolean play);   /* argumentos, arrastrar */
void shortcuts_show(GtkWindow *parent, GtkWidget *menubar);

#endif
