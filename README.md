<p align="center"><img src="data/icons/hicolor/128x128/apps/batradio-logo.png" alt="BatRadio" width="128"></p>

# BatRadio

*El murciélago vive de escuchar.* — *A lightweight internet radio player in
C/GTK2: thousands of stations from Radio Browser, favorites, now playing,
recording. Made for 32-bit Slackware.*

Reproductor de radio por internet liviano, escrito en C con GTK+ 2 y
GStreamer, con aire de equipo de audio de los de antes: el analizador de
barritas, el ecualizador gráfico y el botón de grabar, al lado de la lista
de radios. También se puede tener vertical, como Goodvibes. Slackware 15.0
no trae ningún programa así, y BatRadio anda bien en una máquina vieja de
32 bits con poca memoria.

<p align="center"><img src="data/screenshots/horizontal.png" alt="BatRadio horizontal: la radio con su ícono, las barritas, grabando, el ecualizador y la lista" width="640"></p>

| Vertical (*Ver → Disposición*) |
|---|
| <img src="data/screenshots/vertical.png" width="390" alt="BatRadio vertical, con la lista abajo"> |

## La familia

Ocho programas chicos y rápidos en C con GTK+ 2, con el mismo aspecto, el
mismo instalador y las mismas traducciones. Andan bien en máquinas viejas y
en Slackware 15.0 de 32 bits. Los logos son del mismo juego, en estilo
GNUstep / WindowMaker: cada animal, de perfil, con su objeto. En la barra
de tareas y en el dock, el ícono muestra lo que hace cada programa, con su
forma y su color para reconocerlo de un vistazo, y el animalito chico. La barra de herramientas
(RhinoChat no tiene, como Pidgin) se ve igual en todos: normal, con los íconos y el nombre abajo, o compacta,
solo con íconos chicos (*Ver → Barra de herramientas compacta*, *Ctrl+Alt+H*).

| Logo | Ícono | Programa | Para qué |
|---|---|---|---|
| <img src="https://raw.githubusercontent.com/asterismo/lynxview/main/data/icons/hicolor/48x48/apps/lynxview-logo.png" width="32" alt=""> | <img src="https://raw.githubusercontent.com/asterismo/lynxview/main/data/icons/hicolor/32x32/apps/lynxview.png" width="32" alt=""> | [**LynxView**](https://github.com/asterismo/lynxview) | visor de imágenes al estilo IrfanView |
| <img src="https://raw.githubusercontent.com/asterismo/rhinochat/main/data/icons/rhinochat-logo-48.png" width="32" alt=""> | <img src="https://raw.githubusercontent.com/asterismo/rhinochat/main/data/icons/rhinochat-32.png" width="32" alt=""> | [**RhinoChat**](https://github.com/asterismo/rhinochat) | mensajería XMPP (Jabber) al estilo Pidgin |
| <img src="https://raw.githubusercontent.com/asterismo/pelicanmail/main/data/icons/hicolor/48x48/apps/pelicanmail-logo.png" width="32" alt=""> | <img src="https://raw.githubusercontent.com/asterismo/pelicanmail/main/data/icons/hicolor/32x32/apps/pelicanmail.png" width="32" alt=""> | [**PelicanMail**](https://github.com/asterismo/pelicanmail) | correo al estilo Sylpheed, con OpenPGP |
| <img src="https://raw.githubusercontent.com/asterismo/otternews/main/data/icons/hicolor/48x48/apps/otternews-logo.png" width="32" alt=""> | <img src="https://raw.githubusercontent.com/asterismo/otternews/main/data/icons/hicolor/32x32/apps/otternews.png" width="32" alt=""> | [**OtterNews**](https://github.com/asterismo/otternews) | grupos de noticias (Usenet/NNTP) leídos como un foro |
| <img src="https://raw.githubusercontent.com/asterismo/crowfiler/main/data/icons/hicolor/48x48/apps/crowfiler-logo.png" width="32" alt=""> | <img src="https://raw.githubusercontent.com/asterismo/crowfiler/main/data/icons/hicolor/32x32/apps/crowfiler.png" width="32" alt=""> | [**CrowFiler**](https://github.com/asterismo/crowfiler) | archivos, a medio camino entre ROX-Filer y PCManFM |
| <img src="https://raw.githubusercontent.com/asterismo/owledit/main/data/icons/hicolor/48x48/apps/owledit-logo.png" width="32" alt=""> | <img src="https://raw.githubusercontent.com/asterismo/owledit/main/data/icons/hicolor/32x32/apps/owledit.png" width="32" alt=""> | [**OwlEdit**](https://github.com/asterismo/owledit) | editor de texto al estilo Geany, con edición en varias columnas |
| <img src="https://raw.githubusercontent.com/asterismo/dogreader/main/data/icons/hicolor/48x48/apps/dogreader-logo.png" width="32" alt=""> | <img src="https://raw.githubusercontent.com/asterismo/dogreader/main/data/icons/hicolor/32x32/apps/dogreader.png" width="32" alt=""> | [**DogReader**](https://github.com/asterismo/dogreader) | lector de PDF liviano, para leer y corregir con comentarios |
| <img src="https://raw.githubusercontent.com/asterismo/batradio/main/data/icons/hicolor/48x48/apps/batradio-logo.png" width="32" alt=""> | <img src="https://raw.githubusercontent.com/asterismo/batradio/main/data/icons/hicolor/32x32/apps/batradio.png" width="32" alt=""> | [**BatRadio**](https://github.com/asterismo/batradio) | radio por internet, al estilo Goodvibes |

Todos se compilan con `make`, se instalan con `make install` y traen
SlackBuild; los que ya tienen `./install.sh` y `./uninstall.sh` los usan
igual.

## Estado

**Versión 0.5.0: etapas 1 a 5 de 7.** Escuchar (la lista con radios de
ejemplo, el tema que suena, las listas `.m3u`/`.pls`/`.xspf`, la
reconexión automática), el equipo de audio (las dos disposiciones, las
barritas, el ecualizador, grabar y los íconos de las radios), la lista
(editar, ordenar, estilos, buscar, importar y exportar), el buscador de
Radio Browser, y la bandeja del sistema con una sola ventana. El
historial y las notificaciones vienen en las etapas siguientes (ver
[Plan](#plan)).

## Qué hace (versión 0.5.0)

- **En la bandeja del sistema** (la del panel de XFCE, LXDE, MATE,
  fbpanel, stalonetray, wmsystemtray en WindowMaker…), con el ícono de
  BatRadio: **en color mientras suena**, apagado si está parada. Al pasar
  el mouse dice la radio, el tema y si está sonando o grabando.
  - **Clic**: muestra o esconde la ventana. **Clic del medio**: escuchar o
    parar. **Rueda**: el volumen.
  - **Clic derecho**, el menú: arriba la radio y el tema; *Escuchar* /
    *Parar*, *Radio anterior*, *Radio siguiente*, *Silencio*, *Grabar*;
    **Radios ▸**, toda la lista para elegir, con un submenú por estilo (la
    que suena, en negrita); *Buscar radios en internet…*, *Mostrar
    BatRadio* y *Salir*. Son los mismos comandos que los de la ventana:
    dicen y hacen lo mismo.
  - **Cerrar la ventana la esconde en la bandeja y la radio sigue
    sonando**; *Salir* (*Ctrl+Q*, o desde la bandeja) termina BatRadio. Si
    no hay bandeja (WindowMaker solo, por ejemplo), cerrar la ventana sale,
    como siempre; y si el panel se cierra con la ventana escondida, la
    ventana vuelve sola.
  - Las dos cosas se apagan en *Ver → Ícono en la bandeja del sistema* y
    *Ver → Al cerrar la ventana, sigue en la bandeja*.
  - `batradio --tray` arranca escondido en la bandeja: para ponerlo en el
    inicio de la sesión (en XFCE, *Configuración → Sesión e inicio →
    Inicio automático*). Si a los 3 segundos no apareció ninguna bandeja,
    se muestra la ventana.
- **Una sola ventana**: si BatRadio ya está abierto y se lo vuelve a abrir
  (del menú, el dock, CrowFiler con una `.m3u`, o `batradio DIRECCIÓN` en
  una terminal), no se abre otro: el que ya está trae su ventana al frente
  (aunque estuviera escondida en la bandeja) y agrega y pone la radio, si
  se le pasó una. Se hablan por un socket Unix en `$XDG_RUNTIME_DIR` (sin
  D-Bus), uno por usuario y por pantalla de X. `batradio
  --new-instance` abre otro igual.

- **Buscar radios en internet** (*Ctrl+B*, o *Buscar* en la barra), en
  [Radio Browser](https://www.radio-browser.info), un directorio libre
  de decenas de miles de radios, hecho por su comunidad:
  - por **nombre**, **estilo** (como lo llaman las radios, en inglés:
    *jazz*, *rock*, *tango*, *news*… con los más comunes para elegir) y
    **país** (de entrada, el del idioma: con `es_UY`, Uruguay; los nombres
    de los países salen de iso-codes, en castellano). Se ordenan por las
    más votadas, las más escuchadas, las de moda o por nombre; *Más
    resultados* trae las 100 siguientes;
  - cada resultado con su **ícono**, de dónde es, sus estilos y la
    calidad (*MP3 · 128 kbps*);
  - **doble clic** (o *Escuchar*) la pone a sonar **sin agregarla**: arriba
    dice «no está en tu lista»;
  - **un clic en el +** del renglón (o *Insert*, o *Agregar a la lista*
    con varias elegidas) la **agrega**, con su ícono, su página y un
    estilo: uno de los que ya tenés si coincide con alguna de sus
    etiquetas (*jazz* → *Jazz*), si no su primera etiqueta, y si no tiene,
    el país. Si es la que estaba sonando, pasa a ser la de la lista. Las
    que ya están en tu lista llevan una tilde.
  - Se recuerdan el país y el orden elegidos.
  - Los servidores de Radio Browser se averiguan por DNS (como pide su
    documentación) y, si uno no contesta, se prueba con otro. Buscar
    consulta a radio-browser.info, y escuchar o agregar una radio le avisa
    que alguien la eligió (así saben cuáles se usan); no se manda nada más.

- **Dos disposiciones** (*Ver → Disposición*):
  - **Horizontal**, la que viene: a la izquierda el equipo de audio (la
    radio con su ícono grande, el tema, las barritas, grabar, el volumen y
    el ecualizador) y a la derecha la lista de radios. El ancho del panel
    se arrastra y se recuerda.
  - **Vertical**, como Goodvibes: arriba lo que suena, las barritas y
    grabar, y abajo la lista. El ecualizador se prende aparte
    (*Ctrl+E*), para no quitarle lugar a la lista.
  - Cada una recuerda su tamaño de ventana. *Ctrl+Alt+1* y *Ctrl+Alt+2*
    pasan de una a otra.
- **Las barritas**, como el analizador de un equipo hi‑fi viejo: 20 bandas
  de 32 Hz a 16 kHz, hechas de segmentos verdes, amarillos y rojos sobre
  fondo negro, con el pico de cada banda que queda un momento arriba y
  cae despacio. Salen del elemento `spectrum` de GStreamer.
  *Ver → Espectro* (*Ctrl+Alt+S*) las apaga, y entonces GStreamer ni las
  calcula (para la máquina más vieja).
- **El ecualizador gráfico** de 10 bandas (30 Hz a 16 kHz, ±12 dB), con
  ajustes hechos (Plano, Rock, Pop, Jazz, Clásica, Electrónica, Voz, Más
  graves, Más agudos, Loudness) y una casilla para prenderlo y apagarlo.
  Doble clic en una banda la vuelve a 0. Se recuerda.
- **Grabar** (*Ctrl+R*, o el botón rojo): lo que suena se guarda **tal
  cual llega, sin recodificar** (el MP3 queda MP3; el AAC, AAC), en
  `~/Música/BatRadio/`, con el nombre de la radio, la fecha y la hora. Se
  ve el tiempo y lo que lleva; el botón de la carpeta la abre. Graba por
  una segunda conexión, sin los títulos metidos en el medio, y si se
  corta vuelve a conectar y sigue en el mismo archivo. Cambiar de radio
  termina la grabación. Las radios HLS (`.m3u8`) todavía no se pueden
  grabar.
- **Los íconos de las radios**, en la lista y grande arriba:
  - los que trae la lista (`tvg-logo="…"`, como en las listas de IPTV);
  - si no, el de la página de la radio (el `homepage="…"` de la lista, o
    el que manda la radio al sonar): el `apple-touch-icon`, la imagen de
    la página si es cuadrada, o el *favicon*. Se bajan de a uno, de fondo,
    y quedan en `~/.cache/batradio/logos/`;
  - **uno propio**: clic derecho sobre la radio → *Elegir un ícono…*
    (cualquier imagen; se guarda en `~/.config/batradio/logos/`).
    *Quitar mi ícono* vuelve al de la radio.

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
- **Editar una radio** (*F2*, o clic derecho → *Editar la radio…*): el
  nombre, la dirección, el estilo, la página web y el ícono (uno propio, o
  volver al de la radio). Si se cambia la dirección de la que suena, se
  vuelve a conectar.
- **Los estilos, como carpetas**: arriba de la lista, *Todos los estilos
  (32)*, *Jazz (3)*, *Uruguay (2)*… muestra solo las radios de uno.
  *Lista → Cambiar el nombre del estilo…* lo cambia en todas sus radios.
- **Buscar** (*Ctrl+F*): el cuadro de al lado deja solo las radios cuyo
  nombre o estilo tiene lo que se escribe; *↓* o *Enter* pasan a la lista
  y *Esc* lo borra.
- **Ordenar**: **arrastrando** cada radio a su lugar (con todos los
  estilos a la vista), con *Alt+↑* / *Alt+↓*, o todo junto con *Lista →
  Ordenar por nombre* u *Ordenar por estilo*. El orden se guarda; la radio
  que suena sigue marcada.
- **Importar una lista** (*Ctrl+O*, *Radio → Importar una lista…*): uno o
  varios `.m3u`, `.pls` o `.xspf`. Pregunta si **agregar** las radios a tu
  lista (las que ya están no se repiten) o **reemplazarla** (la de antes
  queda guardada en `~/.config/batradio/radios.m3u.anterior`). Se traen el
  estilo, el ícono y la página, si la lista los tiene. Un `.pls` de una
  sola radio con varios servidores de repuesto se agrega como una radio.
- **Exportar la lista** (*Mayús+Ctrl+S*, *Radio → Exportar la lista…*),
  para pasarla a otra máquina o a otro programa:
  - **`.m3u`**: con el estilo (`group-title`), el ícono (`tvg-logo`) y la
    página (`homepage`); es la que conviene para volver a importarla.
  - **`.xspf`**: también con todo (`<image>`, `<info>` y el estilo en un
    `<meta>`).
  - **`.pls`**: solo las direcciones y los nombres (el formato no tiene
    más), para reproductores viejos.
  - El formato sale de la extensión del nombre; si no tiene, del tipo
    elegido abajo en el diálogo.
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
- **Liviano**: la ventana no espera nunca a la red (las listas y los
  íconos se bajan en un hilo aparte) y GStreamer solo arma la parte de
  sonido, sin video. Sonando una radio MP3, con las barritas, BatRadio
  ocupa unos 75 MB (medido en 64 bits; sin las barritas, unos 50 MB).

## Dependencias

**Slackware 15.0** (32 o 64 bits)

| Paquete | Serie | Para qué |
|---|---|---|
| `gtk+2`, `glib2` | l | interfaz |
| `gstreamer`, `gst-plugins-base` | l | el sonido |
| `gst-plugins-good` | l | las radios por http, los títulos de los temas (ICY), MP3, el ecualizador y las barritas |
| `gst-plugins-libav` | l | AAC (opcional: algunas radios) |
| `gst-plugins-bad-free` | l | HLS, `.m3u8` (opcional: algunas radios) |
| `glib-networking` | l | las radios por https |
| `json-glib` | l | el buscador de Radio Browser |
| `iso-codes` | l | los nombres de los países en castellano (opcional) |
| `curl` | n | bajar las listas `.pls` y `.m3u` y los íconos, y grabar |
| `xdg-utils` | x | abrir la página de la radio (respaldo de `xdg-open`) |
| `gcc`, `make`, `pkg-config` | d | compilar |
| `gettext-tools` | d | traducciones (opcional) |

Todo viene en la instalación completa de Slackware 15.0 (GTK+ 2.24.33,
GLib 2.70, GStreamer 1.18.5, json-glib 1.6.6, curl 7.81). BatRadio no usa nada de GLib más
nuevo que la 2.70 (`make check-glib` lo comprueba).

**Debian / Ubuntu**

```sh
sudo apt install build-essential pkg-config gettext libgtk2.0-dev \
    libgstreamer1.0-dev libgstreamer-plugins-base1.0-dev libcurl4-openssl-dev \
    libjson-glib-dev iso-codes gstreamer1.0-plugins-base gstreamer1.0-plugins-good \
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
SlackBuilds.org, con `batradio-0.5.0.tar.gz` en `slackbuild/`.

## Desinstalar

```sh
./uninstall.sh                # quita lo que instaló install.sh o el paquete
./uninstall.sh --purge        # además borra tu configuración (pregunta antes)
```

Si se instaló como paquete de Slackware, `uninstall.sh` usa `removepkg`
(también se puede correr `removepkg batradio` directamente). Si se instaló
a mano: `sudo make uninstall`, con el mismo `PREFIX`.

`--purge` borra `~/.config/batradio` (las preferencias, tu lista de radios
y los íconos que elegiste) y `~/.cache/batradio` (los íconos bajados). Las
grabaciones (`~/Música/BatRadio`) no se tocan.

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
| `Ctrl+R` | Grabar | `Ctrl+E` | Ecualizador |
| `Ctrl+Alt+1` / `Ctrl+Alt+2` | Horizontal / vertical | `Ctrl+Alt+S` | Espectro (las barritas) |
| `Ctrl+L` | Agregar una radio | `Ctrl+O` | Importar una lista |
| `Mayús+Ctrl+S` | Exportar la lista | `F2` | Editar la radio |
| `Alt+↑` / `Alt+↓` | Subir / bajar la radio (o arrastrarla) | `Ctrl+F` | Buscar en la lista |
| `Supr` | Quitar de la lista | `Ctrl+C` | Copiar el título del tema |
| `Ctrl+Alt+H` | Barra de herramientas compacta | `F1` | Atajos de teclado |
| `Ctrl+B` | Buscar radios en internet | `Ctrl+Q` | Salir |

## Uso

```
batradio                                     # la lista, con la última radio elegida
batradio https://ice1.somafm.com/groovesalad-128-mp3
batradio misradios.m3u                       # agrega las radios de la lista
batradio --tray                              # escondido en la bandeja (inicio de la sesión)
batradio --new-instance                      # otro BatRadio, aunque ya haya uno abierto
```

Si BatRadio ya está abierto, `batradio` (con o sin radio) usa ese y trae
su ventana al frente.

## Plan

1. ~~**Escuchar**: la ventana con la lista de radios (con radios de
   ejemplo de varios estilos y de Uruguay), agregar y quitar, abrir
   `.m3u`, `.pls` y `.xspf`, escuchar, parar, volumen y silencio, el tema
   que suena (ICY), reconexión automática, aviso claro si falta un plugin
   de GStreamer, F1, Acerca de, README, instalador y SlackBuild~~ ✔
2. ~~**El equipo de audio**: dos disposiciones (horizontal y vertical), las
   barritas, el ecualizador gráfico, grabar sin recodificar, los íconos de
   las radios y un ícono propio para cada una~~ ✔
3. ~~**La lista**: editar, ordenar (arrastrando, con el teclado o todo
   junto), los estilos como carpetas, buscar, importar y exportar
   (`.m3u`, `.pls`, `.xspf`; agregar o reemplazar)~~ ✔
4. ~~**Buscador de Radio Browser** (radio-browser.info): por nombre, estilo
   y país (Uruguay de entrada si el idioma es `es_UY`), escuchar sin
   agregar, **agregar a la lista con un clic**, con su ícono~~ ✔
5. ~~**Bandeja del sistema** (con su menú; seguir sonando con la ventana
   cerrada; `--tray`) y **una sola ventana** (abrirlo otra vez trae al
   frente la que está)~~ ✔
6. **Historial de temas** (lo que sonó en cada radio, con la hora; copiar,
   buscar), grabar cortando por tema y **temporizador** para apagar
7. **Notificaciones** del tema nuevo (libnotify), teclas multimedia aunque
   la ventana no esté activa, MPRIS por D-Bus (GDBus), **Preferencias**
   (la carpeta de grabaciones, entre otras), y pulido del README

## Estructura

```
data/           lanzador .desktop, radios.m3u (las radios de ejemplo), ícono y capturas
po/             traducciones (plantilla .pot y un .po por idioma)
slackbuild/     SlackBuild y build-all.sh para el paquete .tgz
install.sh      instalador; uninstall.sh lo deshace
src/main.c      arranque, argumentos
src/window.c    ventana: las dos disposiciones, lo que suena, la lista, menú,
                barra de herramientas, barra de estado, agregar, abrir,
                arrastrar, grabar, elegir el ícono
src/player.c    el reproductor: GStreamer (playbin) con el filtro propio
                (ecualizador y spectrum), las listas de cada radio,
                reconexión, títulos (ICY), qué plugin falta
src/playlist.c  leer listas .m3u, .pls y .xspf
src/fetch.c     bajar por HTTP con libcurl, en un hilo aparte
src/stations.c  la lista de radios (~/.config/batradio/radios.m3u)
src/shortcuts.c Ayuda → Atajos de teclado, armada desde los menús
src/tbstyle.c   barra de herramientas normal o compacta (igual en la familia)
src/spectrum.c  las barritas (cairo)
src/equalizer.c el ecualizador gráfico de 10 bandas
src/record.c    grabar: segunda conexión con libcurl, directo al archivo
src/logos.c     los íconos de las radios: bajarlos, guardarlos, el propio
src/browser.c   el buscador de Radio Browser (json-glib)
src/tray.c      la bandeja del sistema (GtkStatusIcon) y su menú
src/single.c    una sola ventana: el socket Unix entre el que está y el nuevo
src/prefs.c     preferencias
```

```
data/icons/     el ícono y el logo (SVG y PNG de 16 a 256 px)
data/icons/make_icons.py  los dibuja, igual en toda la familia (make icons)
```

Para probar sin placa de sonido (en una máquina virtual, por ejemplo):
`BATRADIO_AUDIO_SINK=fakesink ./batradio`. Para probar el buscador con
otro servidor que conteste como Radio Browser:
`BATRADIO_RB_SERVER=http://127.0.0.1:8765 ./batradio`.

## Ícono

Hay dos dibujos, los dos en `data/icons/make_icons.py`, el mismo archivo en
los ocho programas de la familia, así todos siguen siendo del mismo juego
(estilo GNUstep / WindowMaker: luz arriba a la izquierda, sombra suave y
contorno fino):

- **El ícono** (`batradio.svg` y PNG de 16 a 256 px): la radio de mesa de
  madera (parlante de tela, dial con la aguja roja, dos perillas y la antena),
  en grande y llenando el cuadrado, con el murciélago volando chico abajo a la
  izquierda. De 16 a 24 px va sin el animalito y con el contorno más grueso.
  Es el de la ventana, la barra de tareas, el menú y el dock de WindowMaker:
  cada programa de la familia tiene su forma y su color, para reconocerlo de
  un vistazo.
- **El logo** (`batradio-logo.svg` y PNG de 48 a 256 px): un murciélago
  orejón gris, de orejas rosadas enormes, volando con las alas abiertas, y
  la radio abajo a la derecha, con la antena apoyada contra el hocico. Va
  en *Ayuda → Acerca de* y en este README.

<p align="center"><img src="data/icons/hicolor/48x48/apps/batradio.png" alt="ícono a 48 px" width="48" height="48"> &nbsp; <img src="data/icons/hicolor/24x24/apps/batradio.png" alt="ícono a 24 px" width="24" height="24"> &nbsp; <img src="data/icons/hicolor/16x16/apps/batradio.png" alt="ícono a 16 px" width="16" height="16"> &nbsp; &nbsp; &nbsp; <img src="data/icons/hicolor/64x64/apps/batradio-logo.png" alt="logo" width="64" height="64"></p>
<p align="center"><sub>El ícono a 48, 24 y 16 px (como en la barra de tareas) y el logo.</sub></p>

Para retocarlos se edita ese archivo y se corre `make icons`.
Necesita `rsvg-convert` (librsvg, serie l de Slackware; `librsvg2-bin` en
Debian/Ubuntu). `python3 data/icons/make_icons.py --hoja logos.png` dibuja
los ocho juntos, íconos y logos.

## Apoyá el proyecto

Este programa y los demás de la familia son software libre, hechos en
Uruguay en mis ratos libres. Si te sirven y querés ayudar a que la manada
siga creciendo, podés hacer una donación por PayPal:

<p align="center"><a href="https://www.paypal.com/donate/?hosted_button_id=79X56QG5C8SQ6"><img src="https://img.shields.io/badge/Donar_con-PayPal-00457C?style=for-the-badge" alt="Donar con PayPal"></a></p>

También ayuda mucho avisar de errores, proponer mejoras o sumar una
traducción. ¡Gracias!

## Licencia

Código: GNU GPL v3 o posterior (ver `COPYING`). Copyright © 2026 Santiago Roland Alvarez (@asterismo).
Ícono: CC BY-SA 4.0.
