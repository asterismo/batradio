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
#define BAT_VERSION "0.5.0"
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
    char *logo;       /* tvg-logo="…" */
    char *homepage;   /* homepage="…" (la página de la radio) */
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
#define PLAYER_BARS 20
/* las barritas: n valores en dB (de -80 a 0), unas 20 veces por segundo */
typedef void (*PlayerSpectrum)(const float *db, int n, gpointer data);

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
const char *player_stream_uri(Player *p); /* la dirección del sonido que suena (para grabar) */
gboolean    player_has_eq(Player *p);
gboolean    player_has_spectrum(Player *p);
void        player_set_eq_band(Player *p, int band, double db);   /* 0 a 9, en dB */
void        player_set_spectrum(Player *p, PlayerSpectrum cb, gpointer data);  /* NULL: apagado */

/* ---- la lista de radios (stations.c) -------------------------------- */

enum {
    ST_ICON,     /* char*: ícono de estado (sonando, conectando…) o NULL */
    ST_NAME,
    ST_GENRE,
    ST_URI,
    ST_AUTO,     /* gboolean: el nombre es provisorio (el host), se cambia por el
                    que da la radio */
    ST_LOGO,     /* GdkPixbuf: el ícono de la radio, chico, o NULL */
    ST_LOGO_URL, /* tvg-logo */
    ST_HOMEPAGE, /* la página de la radio */
    ST_N
};

GtkListStore *stations_load(void);
gboolean      stations_save(GtkListStore *store);
gboolean      stations_export(GtkListStore *store, const char *path, PlKind kind, GError **err);
void          stations_backup(void);   /* radios.m3u → radios.m3u.anterior */
void          stations_append(GtkListStore *store, GtkTreeIter *it, const char *name,
                              const char *genre, const char *uri, gboolean autoname);
void          stations_append_entry(GtkListStore *store, GtkTreeIter *it, PlEntry *e);
gboolean      stations_find(GtkListStore *store, const char *uri, GtkTreeIter *it);

/* ---- preferencias (prefs.c, ~/.config/batradio/batradio.conf) ------- */

#define EQ_BANDS 10
typedef enum { LAYOUT_HORIZONTAL, LAYOUT_VERTICAL } BatLayout;

typedef struct {
    int      width, height;         /* la ventana horizontal */
    int      vwidth, vheight;       /* la ventana vertical */
    BatLayout layout;
    int      paned;                 /* el ancho del panel izquierdo (horizontal) */
    gboolean show_eq, show_eq_v;      /* el ecualizador, en la horizontal y en la vertical */
    gboolean show_spectrum;
    gboolean eq_on;
    double   eq[EQ_BANDS];          /* dB */
    double   volume;        /* 0 a 1 */
    gboolean mute;
    char    *last_uri;      /* la última radio que sonó */
    char    *last_dir;      /* la última carpeta de Abrir */
    gboolean show_tray;     /* el ícono en la bandeja del sistema */
    gboolean close_to_tray; /* cerrar la ventana la esconde en la bandeja */
    char    *rb_country;    /* buscador: el país (código), "" = todos, NULL = el del idioma */
    int      rb_order;      /* buscador: cómo ordenar */
} BatPrefs;

extern BatPrefs prefs;
void  prefs_load(void);
void  prefs_save(void);
char *prefs_path(const char *name);   /* ~/.config/batradio/NAME */

/* ---- las barritas (spectrum.c) y el ecualizador (equalizer.c) --------- */

GtkWidget *spectrum_new(void);
void       spectrum_push(GtkWidget *w, const float *db, int n);
GtkWidget *eq_panel_new(Player *p);
void       eq_apply(Player *p);

/* ---- grabar (record.c) ------------------------------------------------ */

typedef void (*RecordDone)(gpointer data);   /* terminó sola (error o se cortó) */
gboolean    record_start(const char *uri, const char *station, const char *codec,
                         RecordDone done, gpointer data, GError **err);
void        record_stop(void);
gboolean    record_active(void);
void        record_status(int *secs, gint64 *bytes, char **path, char **error);
const char *record_dir(void);

/* ---- los íconos de las radios (logos.c) --------------------------------- */

typedef void (*LogoReady)(const char *station_uri, gpointer data);
void       logos_init(LogoReady cb, gpointer data);
GdkPixbuf *logos_get(const char *uri, int size);
void       logos_want(const char *uri, const char *logo_url, const char *homepage, gboolean force);
gboolean   logos_set_custom(const char *uri, const char *file, GError **err);
void       logos_remove_custom(const char *uri);
gboolean   logos_has_custom(const char *uri);
void       logos_rename(const char *old_uri, const char *new_uri);
GdkPixbuf *logos_decode(const char *data, gsize len);   /* NULL si no sirve de ícono */
void       logos_put(const char *uri, GdkPixbuf *pb);

/* ---- la bandeja del sistema (tray.c) --------------------------------- */

void     tray_init(void);
void     tray_set_visible(gboolean on);
gboolean tray_embedded(void);            /* hay bandeja y el ícono está en ella */
void     tray_update(const char *station, const char *title, const char *state,
                     gboolean active, gboolean recording);

/* ---- una sola ventana de BatRadio (single.c) --------------------------- */

gboolean single_forward(int argc, char **argv);  /* TRUE: ya había una, se le pasó todo */
void     single_listen(void);                    /* para que las siguientes nos encuentren */
void     single_cleanup(void);

/* ---- el buscador de Radio Browser (browser.c) ------------------------ */

void browser_show(GtkWindow *parent);
void browser_list_changed(void);   /* para marcar las que ya están en la lista */

/* ---- ventana (window.c) y atajos (shortcuts.c) ---------------------- */

void bat_window_new(void);
void bat_open(const char *location, gboolean play);   /* argumentos, arrastrar */
/* lo que usan la bandeja y la segunda instancia */
GtkAction    *bat_action(const char *name);
GtkTreeModel *bat_stations(void);
const char   *bat_current_uri(void);
void          bat_play_uri(const char *uri);
void          bat_volume_step(double delta);
gboolean      bat_window_shown(void);
void          bat_window_hide(void);
void          bat_present(const char *startup_id);
void          bat_start_hidden(void);
/* lo que usa el buscador */
gboolean bat_has(const char *uri);
void     bat_listen(const char *uri, const char *name, const char *genre,
                    const char *homepage, GdkPixbuf *logo);   /* sin agregarla */
gboolean bat_add(const char *uri, const char *name, const char *genre,
                 const char *logo_url, const char *homepage, GdkPixbuf *logo);
char    *bat_style_for(const char *tags, const char *country);
void shortcuts_show(GtkWindow *parent, GtkWidget *menubar);

#endif
