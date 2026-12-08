<p align="center"><img src="data/icons/hicolor/128x128/apps/batradio-logo.png" alt="BatRadio" width="128"></p>

# BatRadio

*El murciélago vive de escuchar.* — *A lightweight internet radio player in
C/GTK2: thousands of stations from Radio Browser, favorites, now playing,
recording. Made for 32-bit Slackware.*

Reproductor de radio por internet liviano, escrito en C con GTK+ 2 y
GStreamer. Se parece a Goodvibes: arriba la radio que suena y el tema, abajo
la lista de radios. Slackware 15.0 no trae ningún programa así, y BatRadio
anda bien en una máquina vieja de 32 bits con poca memoria.

| Sonando | La lista, con las radios de Uruguay arriba |
|---|---|
| <img src="data/screenshots/principal.png" width="390" alt="BatRadio sonando: la radio, el tema y la lista"> | <img src="data/screenshots/lista.png" width="390" alt="La lista de radios, con las de Uruguay arriba"> |

## La familia

Ocho programas chicos y rápidos en C con GTK+ 2, con el mismo aspecto, el
mismo instalador y las mismas traducciones. Andan bien en máquinas viejas y
en Slackware 15.0 de 32 bits. Los logos son del mismo juego, en estilo
GNUstep / WindowMaker: cada animal, de perfil, con su objeto. En la barra
de tareas y en el dock, el ícono muestra lo que hace cada programa, con el
animalito chico. La barra de herramientas
(RhinoChat no tiene, como Pidgin) se ve igual en todos: normal, con los íconos y el nombre abajo, o compacta,
solo con íconos chicos (*Ver → Barra de herramientas compacta*, *Ctrl+Alt+H*).

| | Programa | Para qué |
|---|---|---|
| <img src="https://raw.githubusercontent.com/asterismo/lynxview/main/data/icons/hicolor/48x48/apps/lynxview-logo.png" width="32" alt=""> | [**LynxView**](https://github.com/asterismo/lynxview) | visor de imágenes al estilo IrfanView |
| <img src="https://raw.githubusercontent.com/asterismo/rhinochat/main/data/icons/rhinochat-logo-48.png" width="32" alt=""> | [**RhinoChat**](https://github.com/asterismo/rhinochat) | mensajería XMPP (Jabber) al estilo Pidgin |
| <img src="https://raw.githubusercontent.com/asterismo/pelicanmail/main/data/icons/hicolor/48x48/apps/pelicanmail-logo.png" width="32" alt=""> | [**PelicanMail**](https://github.com/asterismo/pelicanmail) | correo al estilo Sylpheed, con OpenPGP |
| <img src="https://raw.githubusercontent.com/asterismo/otternews/main/data/icons/hicolor/48x48/apps/otternews-logo.png" width="32" alt=""> | [**OtterNews**](https://github.com/asterismo/otternews) | grupos de noticias (Usenet/NNTP) leídos como un foro |
| <img src="https://raw.githubusercontent.com/asterismo/crowfiler/main/data/icons/hicolor/48x48/apps/crowfiler-logo.png" width="32" alt=""> | [**CrowFiler**](https://github.com/asterismo/crowfiler) | archivos, a medio camino entre ROX-Filer y PCManFM |
| <img src="https://raw.githubusercontent.com/asterismo/owledit/main/data/icons/hicolor/48x48/apps/owledit-logo.png" width="32" alt=""> | [**OwlEdit**](https://github.com/asterismo/owledit) | editor de texto al estilo Geany, con edición en varias columnas |
| <img src="https://raw.githubusercontent.com/asterismo/dogreader/main/data/icons/hicolor/48x48/apps/dogreader-logo.png" width="32" alt=""> | [**DogReader**](https://github.com/asterismo/dogreader) | lector de PDF liviano, para leer y corregir con comentarios |
| <img src="https://raw.githubusercontent.com/asterismo/batradio/main/data/icons/hicolor/48x48/apps/batradio-logo.png" width="32" alt=""> | [**BatRadio**](https://github.com/asterismo/batradio) | radio por internet, al estilo Goodvibes |

Todos se compilan con `make`, se instalan con `make install` y traen
SlackBuild; los que ya tienen `./install.sh` y `./uninstall.sh` los usan
igual.

## Estado

**Versión 0.1.0: etapa 1 de 6 («Escuchar»).** La ventana, la lista de
radios (con radios de ejemplo), escuchar, el volumen, el tema que suena,
las listas `.m3u`/`.pls`/`.xspf` y la reconexión automática. El buscador
de Radio Browser, el ecualizador, grabar y la bandeja del sistema vienen
en las etapas siguientes (ver [Plan](#plan)).

## Qué hace (versión 0.1.0)

- **La ventana, como Goodvibes**: arriba la radio que suena, el tema
  (*Artista - Tema*, lo que manda la radio), el estilo y su página web, y
  el volumen; en el medio la **lista de radios**; abajo, en la barra de
  estado, si está sonando, conectando o cargando, el formato (*MP3 ·
  128 kbps*) y el volumen.
- **Viene con radios de Uruguay** arriba de todo (en *Estilo*, «Uruguay» y
  «Pública»): Océano FM, Radio Pipí
  Cucú y las cuatro públicas (Radio Uruguay, Radio Clásica, Radio Cultura
  y Babel).
- **Y con radios de varios estilos** para empezar: ecléctica, rock,
  metal, pop, jazz, soul y funk, clásica, electrónica, ambient, lounge,
  folk, músicas del mundo, reggae y años 70 (Radio Paradise, FIP, France
  Musique, Radio Swiss Jazz/Classic/Pop y varias de SomaFM). Todas
  transmiten en MP3 (también las de Uruguay), así que alcanza con
  gst-plugins-good. Se quitan con
  *Supr* y se agregan otras con *Ctrl+L*.
- **Escuchar**: doble clic o *Enter* en la lista, *Espacio* para
  escuchar o parar, *Ctrl+←* / *Ctrl+→* para la radio anterior o la
  siguiente. Las teclas multimedia del teclado también andan con la
  ventana activa.
- **Volumen**: la barrita de arriba a la derecha, `+` y `-`,
  *Ctrl+↑* / *Ctrl+↓*, o la rueda del mouse sobre la parte de arriba.
  *Ctrl+M* (o *Silencio*) calla la radio sin cortarla. El volumen sigue
  al oído: la mitad de la barrita suena a la mitad.
- **Agregar una radio** (*Ctrl+L*): su dirección (si hay una copiada, ya
  viene puesta), y si se quiere el nombre y el estilo. Si el nombre queda
  vacío, se usa el que da la radio. También sirve una `.pls`, `.m3u` o
  `.xspf` de la página de la radio.
- **Abrir** (*Ctrl+O*) un `.m3u`, `.pls` o `.xspf`: si trae varias radios,
  se agregan todas, con su estilo (el `group-title` de las `.m3u`); si es
  de una sola radio, se agrega esa.
- **Arrastrar** a la ventana un enlace desde el navegador, o un `.m3u` /
  `.pls` desde CrowFiler, lo agrega y lo pone.
- **Quitar** una radio de la lista (*Supr*, pregunta antes) y **copiar** su
  dirección o el título del tema que suena (*Ctrl+C*, para buscarlo).
- **Las listas de las radios**: GStreamer no lee `.pls` ni `.m3u`, así que
  BatRadio las baja (con libcurl) y prueba sus direcciones en orden: muchas
  radios dan varios servidores de repuesto. Si una dirección sin
  extensión resulta ser una lista, también se da cuenta. Los `.m3u8` de
  HLS van directo a GStreamer.
- **Vuelve a conectar sola** si la radio se corta, deja de mandar sonido
  20 segundos o no contesta: a los 2, 4, 8, 15 y 30 segundos, y después
  cada 30, hasta 12 veces. Arriba se ve la cuenta regresiva. *F5* vuelve a
  conectar a mano.
- **Avisa claro qué falta**: si GStreamer no tiene un plugin para esa
  radio (por ejemplo, el AAC), dice cuál y en qué paquete viene, en
  Slackware y en Debian/Ubuntu.
- **La lista se guarda** en `~/.config/batradio/radios.m3u`, una `.m3u`
  común, que se puede abrir con cualquier otro reproductor. El volumen,
  el tamaño de la ventana y la última radio que sonó, en
  `~/.config/batradio/batradio.conf`. Al abrir BatRadio, esa radio queda
  elegida: *Espacio* y suena.
- **Barra de herramientas** normal (íconos de 24 px con el nombre abajo)
  o compacta (íconos de 16 px, con *Quitar*, *Copiar título* y *Volver a
  conectar* además), con *Ver → Barra de herramientas compacta*
  (*Ctrl+Alt+H*), como en toda la familia.
- **Atajos de teclado** (*F1*): la lista de todos, armada a partir de los
  menús (así nunca queda desactualizada), más los que no están en ningún
  menú.
- **Liviano**: la ventana no espera nunca a la red (las listas se bajan en
  un hilo aparte) y GStreamer solo arma la parte de sonido, sin video.
  Sonando una radio MP3, BatRadio ocupa unos 50 MB (medido en 64 bits).

## Dependencias

**Slackware 15.0** (32 o 64 bits)

| Paquete | Serie | Para qué |
|---|---|---|
| `gtk+2`, `glib2` | l | interfaz |
| `gstreamer`, `gst-plugins-base` | l | el sonido |
| `gst-plugins-good` | l | las radios por http, los títulos de los temas (ICY), MP3 |
| `gst-plugins-libav` | l | AAC (opcional: algunas radios) |
| `gst-plugins-bad-free` | l | HLS, `.m3u8` (opcional: algunas radios) |
| `glib-networking` | l | las radios por https |
| `curl` | n | bajar las listas `.pls` y `.m3u` |
| `xdg-utils` | x | abrir la página de la radio (respaldo de `xdg-open`) |
| `gcc`, `make`, `pkg-config` | d | compilar |
| `gettext-tools` | d | traducciones (opcional) |

Todo viene en la instalación completa de Slackware 15.0 (GTK+ 2.24.33,
GLib 2.70, GStreamer 1.18.5, curl 7.81). BatRadio no usa nada de GLib más
nuevo que la 2.70 (`make check-glib` lo comprueba).

**Debian / Ubuntu**

```sh
sudo apt install build-essential pkg-config gettext libgtk2.0-dev \
    libgstreamer1.0-dev libgstreamer-plugins-base1.0-dev libcurl4-openssl-dev \
    gstreamer1.0-plugins-base gstreamer1.0-plugins-good \
    gstreamer1.0-plugins-bad gstreamer1.0-libav
```

## Instalar

La forma fácil, desde la carpeta del código:

```sh
./install.sh                  # compila e instala en /usr/local
./install.sh --deps           # además instala lo que falte (Debian/Ubuntu)
./install.sh --prefix /usr    # en otro lugar
```

`install.sh` detecta el sistema y revisa las dependencias. Si falta algo,
dice qué instalar; con `--deps` lo instala solo con `apt` en
Debian/Ubuntu. En Slackware no hace falta, porque ya viene todo. También
avisa si a GStreamer le falta algún plugin para escuchar (http, títulos,
AAC, HLS). Pide la contraseña de root (con `sudo` o `su`) solo para el
paso de instalar.

Queda en el menú, en *Multimedia*, y como programa para abrir listas
`.m3u`, `.pls` y `.xspf` (CrowFiler y el escritorio lo ofrecen en *Abrir
con*).

**A mano, con make**

```sh
make
sudo make install             # PREFIX=/usr/local por defecto
```

**Paquete de Slackware (SlackBuild)**

```sh
./install.sh --package
```

Eso usa `slackbuild/build-all.sh`, que arma el `.tgz` de BatRadio con
`slackbuild/batradio.SlackBuild` y lo instala con `upgradepkg`. Los
paquetes quedan en `/tmp`. El SlackBuild detecta solo si la máquina es
i586/i686 (32 bits) o x86_64, y también sirve suelto, al estilo
SlackBuilds.org, con `batradio-0.1.0.tar.gz` en `slackbuild/`.

## Desinstalar

```sh
./uninstall.sh                # quita lo que instaló install.sh o el paquete
./uninstall.sh --purge        # además borra tu configuración (pregunta antes)
```

Si se instaló como paquete de Slackware, `uninstall.sh` usa `removepkg`
(también se puede correr `removepkg batradio` directamente). Si se instaló
a mano: `sudo make uninstall`, con el mismo `PREFIX`.

`--purge` borra `~/.config/batradio` (las preferencias y tu lista de
radios) y `~/.cache/batradio`.

## Idiomas

| Idioma | Código |
|---|---|
| Español (rioplatense) | `es` |
| English (idioma base del código) | `en` |

BatRadio usa el idioma del sistema (`LANG`). Para probar otro sin cambiar
nada:

```sh
LANGUAGE=en batradio
```

Las traducciones están en `po/` y se compilan con `msgfmt` (paquete
`gettext-tools` en Slackware, `gettext` en Debian/Ubuntu). Sin él, el
programa se compila igual, pero solo en inglés. Si el idioma del sistema
no está en la lista, aparece en inglés. Las correcciones son bienvenidas:
se editan en `po/LANG.po` y se prueban con `make` y `./batradio`. Para
agregar un idioma:

```sh
msginit -i po/batradio.pot -o po/pt.po -l pt_BR.UTF-8   # crear y traducir
echo pt >> po/LINGUAS
make
```

Después de cambiar textos en el código, `make pot` actualiza la plantilla
y los `.po`.

## Atajos de teclado

| Tecla | Función | Tecla | Función |
|---|---|---|---|
| `Espacio`, `Ctrl+Espacio` | Escuchar / parar | `F5` | Volver a conectar |
| `Doble clic`, `Enter` | Escuchar la radio de la lista | Escribir | Buscar en la lista |
| `Ctrl+←` / `Ctrl+→` | Radio anterior / siguiente | `Ctrl+M` | Silencio |
| `+` / `-`, `Ctrl+↑` / `Ctrl+↓` | Más fuerte / más bajo | Rueda del mouse | Volumen (arriba) |
| `Ctrl+L` | Agregar una radio | `Ctrl+O` | Abrir una lista |
| `Supr` | Quitar de la lista | `Ctrl+C` | Copiar el título del tema |
| `Ctrl+Alt+H` | Barra de herramientas compacta | `F1` | Atajos de teclado |
| `Ctrl+Q` | Salir | | |

## Uso

```
batradio                                     # la lista, con la última radio elegida
batradio https://ice1.somafm.com/groovesalad-128-mp3
batradio misradios.m3u                       # agrega las radios de la lista
```

## Plan

1. ~~**Escuchar**: la ventana estilo Goodvibes con la lista de radios (con
   radios de ejemplo de varios estilos), agregar y quitar, abrir `.m3u`,
   `.pls` y `.xspf`, escuchar, parar, volumen y silencio, el tema que
   suena (ICY), reconexión automática, aviso claro si falta un plugin de
   GStreamer, F1, Acerca de, README, instalador y SlackBuild~~ ✔
2. **La lista**: editar, ordenar (arrastrando), carpetas o estilos,
   **ícono propio** para cada radio (un archivo de imagen, para las que no
   traen), importar y exportar `.m3u`
3. **Buscador de Radio Browser** (radio-browser.info): por nombre, país
   (Uruguay primero si el idioma es `es_UY`), idioma y estilo; **agregar a
   la lista con un clic**; los **logos de las radios**, bajados y guardados
   en `~/.cache/batradio/`
4. **Historial de temas** (lo que sonó en cada radio, con la hora; copiar,
   buscar) y **sonido**: un **ecualizador** chico de 10 bandas y una
   **gráfica de barritas** como la de un equipo hi‑fi (`equalizer-10bands`
   y `spectrum`, de gst-plugins-good)
5. **Grabar** lo que suena a un archivo (sin recodificar) y **temporizador**
   para apagar
6. **Bandeja del sistema** (seguir sonando con la ventana cerrada),
   **notificaciones** del tema nuevo (libnotify), teclas multimedia aunque
   la ventana no esté activa, MPRIS por D-Bus (GDBus), **Preferencias**, y
   pulido del README

## Estructura

```
data/           lanzador .desktop, radios.m3u (las radios de ejemplo), ícono y capturas
po/             traducciones (plantilla .pot y un .po por idioma)
slackbuild/     SlackBuild y build-all.sh para el paquete .tgz
install.sh      instalador; uninstall.sh lo deshace
src/main.c      arranque, argumentos
src/window.c    ventana: lo que suena, la lista, menú, barra de herramientas,
                barra de estado, agregar, abrir, arrastrar
src/player.c    el reproductor: GStreamer (playbin), las listas de cada radio,
                reconexión, títulos (ICY), qué plugin falta
src/playlist.c  leer listas .m3u, .pls y .xspf
src/fetch.c     bajar por HTTP con libcurl, en un hilo aparte
src/stations.c  la lista de radios (~/.config/batradio/radios.m3u)
src/shortcuts.c Ayuda → Atajos de teclado, armada desde los menús
src/tbstyle.c   barra de herramientas normal o compacta (igual en la familia)
src/prefs.c     preferencias
```

```
data/icons/     el ícono y el logo (SVG y PNG de 16 a 256 px)
data/icons/make_icons.py  los dibuja, igual en toda la familia (make icons)
```

Para probar sin placa de sonido (en una máquina virtual, por ejemplo):
`BATRADIO_AUDIO_SINK=fakesink ./batradio`.

## Ícono

Hay dos dibujos, los dos en `data/icons/make_icons.py`, el mismo archivo en
los ocho programas de la familia, así todos siguen siendo del mismo juego
(estilo GNUstep / WindowMaker: luz arriba a la izquierda, sombra suave y
contorno fino):

- **El ícono** (`batradio.svg` y PNG de 16 a 256 px): la radio de mesa de
  madera en grande (parlante de tela, dial con la aguja roja, dos perillas
  y la antena), con el murciélago chico volando abajo a la izquierda; de
  16 a 24 px, solo la radio. Es el de la ventana, la barra de tareas, el
  menú y el dock de WindowMaker.
- **El logo** (`batradio-logo.svg` y PNG de 48 a 256 px): un murciélago
  orejón gris, de orejas rosadas enormes, volando con las alas abiertas, y
  la radio abajo a la derecha, con la antena apoyada contra el hocico. Va
  en *Ayuda → Acerca de* y en este README.

Para retocarlos se edita ese archivo y se corre `make icons`.
Necesita `rsvg-convert` (librsvg, serie l de Slackware; `librsvg2-bin` en
Debian/Ubuntu). `python3 data/icons/make_icons.py --hoja logos.png` dibuja
los ocho juntos, íconos y logos.

## Licencia

Código: GNU GPL v3 o posterior (ver `COPYING`). Copyright © 2026 Santiago Roland Alvarez (@asterismo).
Ícono: CC BY-SA 4.0.
