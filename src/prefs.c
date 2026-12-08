/* prefs.c - preferencias (~/.config/batradio/batradio.conf)
 *
 * Copyright (C) 2026 Santiago Roland Alvarez (@asterismo)
 * Licencia: GNU GPL v3 o posterior. Ver COPYING.
 */
#include "batradio.h"

BatPrefs prefs = { 460, 580, 0.7, FALSE, NULL, NULL };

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

        n = g_key_file_get_integer(kf, "ventana", "ancho", &e);
        if (!e && n > 200)
            prefs.width = n;
        g_clear_error(&e);
        n = g_key_file_get_integer(kf, "ventana", "alto", &e);
        if (!e && n > 200)
            prefs.height = n;
        g_clear_error(&e);
        d = g_key_file_get_double(kf, "sonido", "volumen", &e);
        if (!e)
            prefs.volume = CLAMP(d, 0, 1);
        g_clear_error(&e);
        prefs.mute = g_key_file_get_boolean(kf, "sonido", "silencio", NULL);
        prefs.last_uri = g_key_file_get_string(kf, "radio", "ultima", NULL);
        prefs.last_dir = g_key_file_get_string(kf, "archivos", "ultima_carpeta", NULL);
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
    g_key_file_set_double(kf, "sonido", "volumen", prefs.volume);
    g_key_file_set_boolean(kf, "sonido", "silencio", prefs.mute);
    if (prefs.last_uri)
        g_key_file_set_string(kf, "radio", "ultima", prefs.last_uri);
    if (prefs.last_dir)
        g_key_file_set_string(kf, "archivos", "ultima_carpeta", prefs.last_dir);
    data = g_key_file_to_data(kf, NULL, NULL);
    g_mkdir_with_parents(dir, 0700);
    g_file_set_contents(path, data, -1, NULL);
    g_free(data);
    g_free(dir);
    g_free(path);
    g_key_file_free(kf);
}
