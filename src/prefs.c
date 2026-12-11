/* prefs.c - preferencias (~/.config/batradio/batradio.conf)
 *
 * Copyright (C) 2026 Santiago Roland Alvarez (@asterismo)
 * Licencia: GNU GPL v3 o posterior. Ver COPYING.
 */
#include "batradio.h"

BatPrefs prefs = {
    .width = 860, .height = 560, .vwidth = 560, .vheight = 640,
    .layout = LAYOUT_HORIZONTAL, .paned = 400, .show_eq = TRUE, .show_spectrum = TRUE,
    .show_tray = TRUE, .close_to_tray = TRUE,
    .eq_on = TRUE, .volume = 0.7,
};

char *
prefs_path(const char *name)
{
    return g_build_filename(g_get_user_config_dir(), BAT_APP, name, NULL);
}

void
prefs_load(void)
{
    GKeyFile *kf = g_key_file_new();
    char     *path = prefs_path("batradio.conf");

    if (g_key_file_load_from_file(kf, path, G_KEY_FILE_NONE, NULL)) {
        GError *e = NULL;
        int     n;
        double  d;

        /* ancho y alto son los de la horizontal; en la 0.1.0 eran los de la
         * única ventana (vertical) */
        n = g_key_file_get_integer(kf, "ventana", "ancho", &e);
        if (!e && n > 200)
            *(g_key_file_has_key(kf, "ventana", "disposicion", NULL) ? &prefs.width : &prefs.vwidth) = n;
        g_clear_error(&e);
        n = g_key_file_get_integer(kf, "ventana", "alto", &e);
        if (!e && n > 200)
            *(g_key_file_has_key(kf, "ventana", "disposicion", NULL) ? &prefs.height : &prefs.vheight) = n;
        g_clear_error(&e);
        n = g_key_file_get_integer(kf, "ventana", "ancho_vertical", &e);
        if (!e && n > 200)
            prefs.vwidth = n;
        g_clear_error(&e);
        n = g_key_file_get_integer(kf, "ventana", "alto_vertical", &e);
        if (!e && n > 200)
            prefs.vheight = n;
        g_clear_error(&e);
        n = g_key_file_get_integer(kf, "ventana", "panel", &e);
        if (!e && n > 150)
            prefs.paned = n;
        g_clear_error(&e);
        {
            char *l = g_key_file_get_string(kf, "ventana", "disposicion", NULL);
            if (l)
                prefs.layout = g_str_equal(l, "vertical") ? LAYOUT_VERTICAL : LAYOUT_HORIZONTAL;
            g_free(l);
        }
        if (g_key_file_has_key(kf, "ventana", "ecualizador", NULL))
            prefs.show_eq = g_key_file_get_boolean(kf, "ventana", "ecualizador", NULL);
        if (g_key_file_has_key(kf, "ventana", "ecualizador_vertical", NULL))
            prefs.show_eq_v = g_key_file_get_boolean(kf, "ventana", "ecualizador_vertical", NULL);
        if (g_key_file_has_key(kf, "ventana", "espectro", NULL))
            prefs.show_spectrum = g_key_file_get_boolean(kf, "ventana", "espectro", NULL);
        if (g_key_file_has_key(kf, "bandeja", "icono", NULL))
            prefs.show_tray = g_key_file_get_boolean(kf, "bandeja", "icono", NULL);
        if (g_key_file_has_key(kf, "bandeja", "cerrar_a_la_bandeja", NULL))
            prefs.close_to_tray = g_key_file_get_boolean(kf, "bandeja", "cerrar_a_la_bandeja", NULL);
        if (g_key_file_has_key(kf, "ecualizador", "prendido", NULL))
            prefs.eq_on = g_key_file_get_boolean(kf, "ecualizador", "prendido", NULL);
        {
            gsize   len = 0;
            double *v = g_key_file_get_double_list(kf, "ecualizador", "bandas", &len, NULL);
            gsize   i;
            for (i = 0; v && i < len && i < EQ_BANDS; i++)
                prefs.eq[i] = CLAMP(v[i], -12, 12);
            g_free(v);
        }
        d = g_key_file_get_double(kf, "sonido", "volumen", &e);
        if (!e)
            prefs.volume = CLAMP(d, 0, 1);
        g_clear_error(&e);
        prefs.mute = g_key_file_get_boolean(kf, "sonido", "silencio", NULL);
        prefs.last_uri = g_key_file_get_string(kf, "radio", "ultima", NULL);
        prefs.last_dir = g_key_file_get_string(kf, "archivos", "ultima_carpeta", NULL);
        prefs.rb_country = g_key_file_get_string(kf, "buscador", "pais", NULL);
        n = g_key_file_get_integer(kf, "buscador", "orden", &e);
        if (!e)
            prefs.rb_order = CLAMP(n, 0, 3);
        g_clear_error(&e);
    }
    g_key_file_free(kf);
    g_free(path);
}

void
prefs_save(void)
{
    GKeyFile *kf = g_key_file_new();
    char     *path = prefs_path("batradio.conf"), *dir = g_path_get_dirname(path), *data;

    g_key_file_set_integer(kf, "ventana", "ancho", prefs.width);
    g_key_file_set_integer(kf, "ventana", "alto", prefs.height);
    g_key_file_set_integer(kf, "ventana", "ancho_vertical", prefs.vwidth);
    g_key_file_set_integer(kf, "ventana", "alto_vertical", prefs.vheight);
    g_key_file_set_integer(kf, "ventana", "panel", prefs.paned);
    g_key_file_set_string(kf, "ventana", "disposicion",
                          prefs.layout == LAYOUT_VERTICAL ? "vertical" : "horizontal");
    g_key_file_set_boolean(kf, "ventana", "ecualizador", prefs.show_eq);
    g_key_file_set_boolean(kf, "ventana", "ecualizador_vertical", prefs.show_eq_v);
    g_key_file_set_boolean(kf, "ventana", "espectro", prefs.show_spectrum);
    g_key_file_set_boolean(kf, "bandeja", "icono", prefs.show_tray);
    g_key_file_set_boolean(kf, "bandeja", "cerrar_a_la_bandeja", prefs.close_to_tray);
    g_key_file_set_boolean(kf, "ecualizador", "prendido", prefs.eq_on);
    g_key_file_set_double_list(kf, "ecualizador", "bandas", prefs.eq, EQ_BANDS);
    g_key_file_set_double(kf, "sonido", "volumen", prefs.volume);
    g_key_file_set_boolean(kf, "sonido", "silencio", prefs.mute);
    if (prefs.last_uri)
        g_key_file_set_string(kf, "radio", "ultima", prefs.last_uri);
    if (prefs.last_dir)
        g_key_file_set_string(kf, "archivos", "ultima_carpeta", prefs.last_dir);
    if (prefs.rb_country)
        g_key_file_set_string(kf, "buscador", "pais", prefs.rb_country);
    g_key_file_set_integer(kf, "buscador", "orden", prefs.rb_order);
    data = g_key_file_to_data(kf, NULL, NULL);
    g_mkdir_with_parents(dir, 0700);
    g_file_set_contents(path, data, -1, NULL);
    g_free(data);
    g_free(dir);
    g_free(path);
    g_key_file_free(kf);
}
