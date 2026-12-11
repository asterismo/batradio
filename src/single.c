/* single.c - una sola ventana de BatRadio
 *
 * Copyright (C) 2026 Santiago Roland Alvarez (@asterismo)
 * Licencia: GNU GPL v3 o posterior. Ver COPYING.
 *
 * Si BatRadio ya está abierto y se lo vuelve a abrir (desde el menú, el
 * dock, CrowFiler con una .m3u, o batradio URL en una terminal), el nuevo
 * no abre otra ventana: le pasa lo que recibió al que ya está, que trae su
 * ventana al frente (aunque estuviera escondida en la bandeja), y se va.
 *
 * Se hablan por un socket Unix, sin D-Bus (anda igual en WindowMaker sin
 * sesión de D-Bus, y en NetBSD):
 *
 *     $XDG_RUNTIME_DIR/batradio-<pantalla>.sock
 *
 * (si no hay XDG_RUNTIME_DIR, en ~/.cache). Uno por usuario y por pantalla
 * de X: dos sesiones gráficas a la vez tienen cada una su BatRadio. El
 * nuevo manda renglones de texto:
 *
 *     startup <id>      el id de arranque del lanzador (DESKTOP_STARTUP_ID)
 *     open <dirección>  agregarla a la lista
 *     play <dirección>  agregarla y ponerla
 *     show              traer la ventana al frente
 *
 * Si el socket quedó de un BatRadio que se cerró mal, no contesta: se borra
 * y este pasa a ser el que escucha. batradio --new-instance no pregunta.
 */
#include <string.h>
#include <gio/gio.h>
#include <gio/gunixsocketaddress.h>
#include <glib/gstdio.h>
#include "batradio.h"

#define MAX_LINES 256

static GSocketService *service;
static char           *sock_path;

static char *
socket_path(void)
{
    const char *display = g_getenv("DISPLAY");
    const char *dir = g_get_user_runtime_dir();   /* XDG_RUNTIME_DIR o ~/.cache */
    GString    *d = g_string_new(NULL);
    const char *c;
    char       *name, *path, *dot;

    /* «:0.0» y «:0» son la misma pantalla; «/» no puede ir en un nombre */
    for (c = display && *display ? display : "nodisplay"; *c; c++)
        g_string_append_c(d, (*c == '/' || *c == ':') ? '_' : *c);
    dot = strrchr(d->str, '.');
    if (dot && strrchr(d->str, '_') && dot > strrchr(d->str, '_'))
        g_string_truncate(d, dot - d->str);
    name = g_strdup_printf("%s-%s.sock", BAT_APP, d->str);
    g_mkdir_with_parents(dir, 0700);
    path = g_build_filename(dir, name, NULL);
    g_free(name);
    g_string_free(d, TRUE);
    return path;
}

/* ---- el que llega después -------------------------------------------- */

/* una dirección o un archivo, como lo entiende el que ya está (que tiene
 * otra carpeta actual) */
static char *
absolute(const char *arg)
{
    if (strstr(arg, "://") || g_path_is_absolute(arg) || !g_file_test(arg, G_FILE_TEST_EXISTS))
        return g_strdup(arg);
    {
        char *cwd = g_get_current_dir();
        char *p = g_build_filename(cwd, arg, NULL);
        g_free(cwd);
        return p;
    }
}

gboolean
single_forward(int argc, char **argv)
{
    GSocketClient     *client;
    GSocketAddress    *addr;
    GSocketConnection *conn;
    GOutputStream     *out;
    GString           *msg;
    const char        *sid = g_getenv("DESKTOP_STARTUP_ID");
    int                i, last = 0;
    gboolean           ok, tray = FALSE;

    for (i = 1; i < argc; i++) {
        if (g_str_equal(argv[i], "--new-instance"))
            return FALSE;
        tray |= g_str_equal(argv[i], "--tray");
    }
    sock_path = socket_path();
    client = g_socket_client_new();
    g_socket_client_set_timeout(client, 3);
    addr = g_unix_socket_address_new(sock_path);
    conn = g_socket_client_connect(client, G_SOCKET_CONNECTABLE(addr), NULL, NULL);
    g_object_unref(addr);
    g_object_unref(client);
    if (!conn)
        return FALSE;   /* no hay otro (o quedó un socket viejo: se ve en single_listen) */

    msg = g_string_new(NULL);
    if (sid && *sid)
        g_string_append_printf(msg, "startup %s\n", sid);
    for (i = 1; i < argc; i++)
        if (argv[i][0] != '-')
            last = i;
    for (i = 1; i < argc; i++) {
        char *a;
        if (argv[i][0] == '-' || strchr(argv[i], '\n'))
            continue;
        a = absolute(argv[i]);
        g_string_append_printf(msg, "%s %s\n", i == last ? "play" : "open", a);
        g_free(a);
    }
    if (!tray)   /* --tray (al iniciar la sesión): que siga como estaba */
        g_string_append(msg, "show\n");
    out = g_io_stream_get_output_stream(G_IO_STREAM(conn));
    ok = g_output_stream_write_all(out, msg->str, msg->len, NULL, NULL, NULL);
    g_io_stream_close(G_IO_STREAM(conn), NULL, NULL);
    g_object_unref(conn);
    g_string_free(msg, TRUE);
    return ok;
}

/* ---- el que ya está --------------------------------------------------- */

static gboolean
handle(gpointer data)
{
    GPtrArray *lines = data;
    char      *sid = NULL;
    guint      i;

    for (i = 0; i < lines->len; i++) {
        const char *l = lines->pdata[i];
        if (g_str_has_prefix(l, "startup ")) {
            g_free(sid);
            sid = g_strdup(l + 8);
        } else if (g_str_has_prefix(l, "open ")) {
            bat_open(l + 5, FALSE);
        } else if (g_str_has_prefix(l, "play ")) {
            bat_open(l + 5, TRUE);
        } else if (g_str_equal(l, "show")) {
            bat_present(sid);
        }
    }
    g_free(sid);
    g_ptr_array_free(lines, TRUE);
    return FALSE;
}

/* en un hilo: leer lo que manda el nuevo (son unos pocos renglones) */
static gboolean
on_run(GThreadedSocketService *s, GSocketConnection *conn, GObject *src, gpointer data)
{
    GDataInputStream *in;
    GPtrArray        *lines = g_ptr_array_new_with_free_func(g_free);
    char             *l;
    gsize             len;

    g_socket_set_timeout(g_socket_connection_get_socket(conn), 5);
    in = g_data_input_stream_new(g_io_stream_get_input_stream(G_IO_STREAM(conn)));
    while (lines->len < MAX_LINES &&
           (l = g_data_input_stream_read_line(in, &len, NULL, NULL)) != NULL) {
        if (len < 8192 && g_utf8_validate(l, -1, NULL))
            g_ptr_array_add(lines, l);
        else
            g_free(l);
    }
    g_object_unref(in);
    g_idle_add(handle, lines);
    return TRUE;
}

void
single_listen(void)
{
    GSocketAddress *addr;
    GError         *err = NULL;

    if (!sock_path)
        sock_path = socket_path();
    /* acá no contestó nadie: si hay un socket, es de uno que se cerró mal */
    g_unlink(sock_path);
    service = g_threaded_socket_service_new(2);
    addr = g_unix_socket_address_new(sock_path);
    if (!g_socket_listener_add_address(G_SOCKET_LISTENER(service), addr, G_SOCKET_TYPE_STREAM,
                                       G_SOCKET_PROTOCOL_DEFAULT, NULL, NULL, &err)) {
        g_warning("BatRadio: %s: %s", sock_path, err->message);
        g_error_free(err);
        g_clear_object(&service);
        g_clear_pointer(&sock_path, g_free);
    } else {
        g_chmod(sock_path, 0600);
        g_signal_connect(service, "run", G_CALLBACK(on_run), NULL);
        g_socket_service_start(service);
    }
    g_object_unref(addr);
}

void
single_cleanup(void)
{
    if (service) {
        g_socket_service_stop(service);
        g_socket_listener_close(G_SOCKET_LISTENER(service));
        g_clear_object(&service);
        if (sock_path)
            g_unlink(sock_path);
    }
}
