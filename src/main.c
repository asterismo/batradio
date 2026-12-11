/* main.c - BatRadio: reproductor de radio por internet liviano en GTK2
 *
 * Copyright (C) 2026 Santiago Roland Alvarez (@asterismo)
 *
 * Este programa es software libre: podés redistribuirlo y/o modificarlo
 * bajo los términos de la Licencia Pública General GNU publicada por la
 * Free Software Foundation, versión 3 o (a tu elección) cualquier
 * versión posterior. Se distribuye SIN NINGUNA GARANTÍA. Ver COPYING.
 */
#include <locale.h>
#include "batradio.h"
#include "tbstyle.h"

#ifndef LOCALEDIR
#define LOCALEDIR DATADIR "/locale"
#endif

static void
usage(const char *prog)
{
    g_print(_("Usage: %s [OPTION] [ADDRESS | FILE.m3u | FILE.pls | FILE.xspf ...]\n\n"
              "Adds each station to the list and plays the last one.\n"
              "If BatRadio is already open, it does it there and brings its window to the front.\n\n"
              "  --tray           start hidden in the system tray\n"
              "  --new-instance   open another BatRadio, even if there is one\n"
              "  -h, --help       this help\n"
              "  -v, --version    the version\n"), prog);
}

int
main(int argc, char **argv)
{
    int      i, n = 0;
    gboolean tray = FALSE;

    setlocale(LC_ALL, "");
    /* sin instalar (./batradio desde el código) usa las traducciones de ./locale */
    if (g_file_test("locale/es/LC_MESSAGES/batradio.mo", G_FILE_TEST_EXISTS) &&
        !g_file_test(LOCALEDIR "/es/LC_MESSAGES/batradio.mo", G_FILE_TEST_EXISTS))
        bindtextdomain(GETTEXT_PACKAGE, "locale");
    else
        bindtextdomain(GETTEXT_PACKAGE, LOCALEDIR);
    bind_textdomain_codeset(GETTEXT_PACKAGE, "UTF-8");
    textdomain(GETTEXT_PACKAGE);

    for (i = 1; i < argc; i++) {
        if (g_str_equal(argv[i], "-h") || g_str_equal(argv[i], "--help")) {
            usage(argv[0]);
            return 0;
        }
        if (g_str_equal(argv[i], "-v") || g_str_equal(argv[i], "--version")) {
            g_print("%s %s\n", BAT_NAME, BAT_VERSION);
            return 0;
        }
        if (g_str_equal(argv[i], "--tray"))
            tray = TRUE;
    }

    /* ¿ya hay un BatRadio abierto? Entonces él se encarga, y este se va */
    if (single_forward(argc, argv))
        return 0;

    gtk_init(&argc, &argv);
    gst_init(&argc, &argv);
    fetch_init();
    tbstyle_init(BAT_APP);   /* barra normal o compacta */
    g_set_application_name(BAT_NAME);
    g_set_prgname(BAT_APP);

    /* Ícono: el instalado, o el de ./data/icons si se ejecuta sin instalar */
    gtk_icon_theme_append_search_path(gtk_icon_theme_get_default(), DATADIR "/icons");
    gtk_icon_theme_append_search_path(gtk_icon_theme_get_default(), "data/icons");
    gtk_window_set_default_icon_name(BAT_APP);

    prefs_load();
    if (tray)
        bat_start_hidden();
    bat_window_new();
    single_listen();
    for (i = 1; i < argc; i++)
        if (argv[i][0] != '-')
            n = i;
    for (i = 1; i < argc; i++)
        if (argv[i][0] != '-')
            bat_open(argv[i], i == n);
    gtk_main();
    return 0;
}
