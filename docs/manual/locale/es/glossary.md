# Glossary and style: Spanish

Whoever translates the manual into Spanish follows this file. Every name the program shows stays
English, as `docs/manual/README.md` says ("What stays English"); the rules below are for the prose
around it. A term that is not in the table goes into it when it is first translated.

## Style

**Address.** tú, Spanish of Spain: ordenador, ratón, fotograma, vídeo, magnetófono. «se» impersonal
where no one needs to be addressed. Numbered how-to steps use the imperative («pulsa», «haz clic»).

**Word order.** Prefer «se» impersonal or tú to an English thing-as-subject: «El primer arranque
pregunta...» is a calque. Things do not say, carry or give: «dice», «lleva», «da» are almost always
the English verb copied. «detrás» for "after" in a list means "physically behind": use «después»,
«a continuación». Cross-references: «(ver [X])» in brackets, «se explica en [X]» in a sentence,
not «consulta [X]». Markup as in the English, nothing added.

**Punctuation.** Raya for incisos without inner spaces, as RAE wants: «Los dos relojes —el del
ordenador y el de la tarjeta de sonido— nunca...». In "**X** — text" list items the spaced dash may
stay, or use a colon. Quotes «angulares», inner “inglesas”. Opening ¿ ¡. Headings in sentence case.
"..." as the UI names have it.

**Numbers and units.** Decimal comma: «3,5 MHz», «2,2». A space before % and units, per RAE:
«50 %», «185 MB», «5 ms». Thousands with a space from five digits: «65 536», never a point. Model
names as written: 48K, 128K.

**Examples (current -> better).**
- «El primer arranque pregunta qué máquina ejecutar:» -> «La primera vez que lo abres, Xpeccy+ pregunta qué máquina iniciar:»
- «Un archivo que ya no existe se notifica y se quita de la lista.» -> «Si un archivo ya no existe, se avisa y se quita de la lista.»
- «**DUMP** — la memoria como bytes, con **REG-DUMP**, **FDD** y **CMOS** en pestañas detrás.» -> «**DUMP**: la memoria byte a byte; al lado, las pestañas **REG-DUMP**, **FDD** y **CMOS**.»
- «un 48K hace 50,08 fotogramas por segundo» -> «un 48K va a 50,08 fotogramas por segundo»
- «como tantas muestras de sonido que hacer, y corre hasta hacerlas» -> «en forma de un número de muestras de sonido por generar, y se ejecuta hasta generarlas»
- «Una pausa no descarta nada: lo que espera es lo que viene después.» -> «Una pausa no descarta nada: al reanudar suena justo lo que estaba en cola.»
- «La etiqueta lleva su página, así que no se pone `PAGE/` delante.» -> «La etiqueta ya incluye su página, así que no hace falta `PAGE/` delante.»
- «**Gamma** dice cómo se convierten los números en luz» -> «**Gamma** define cómo se convierten los valores en brillo»

## Terms

| English | Spanish | Note |
|---|---|---|
| contention; contended memory | contención (de memoria); memoria contenida | |
| floating bus; ULA snow | bus flotante; nieve | |
| snapshot | snapshot (m.) | Not «instantánea» (sounds like a photo). |
| screenshot | captura de pantalla; captura after first mention | |
| tape; tape recorder | cinta; magnetófono | |
| image (file) | imagen, always with its kind: imagen de cinta, de disco, de ROM | A bare «imagen» is the picture. |
| picture (what the emulator shows) | la imagen where no file image is near; else la pantalla, lo que se ve | |
| disk; floppy disk | disco; disquete | |
| drive | disquetera; unidad A-D when naming a letter | «unidad» alone is too generic. |
| frame; border | fotograma; borde | Not «cuadro» (Latin America). |
| T-state | estado T | Not «ciclo»: that is an M-cycle or a clock cycle. |
| timings | temporización | Not «tiempos», not «timing». |
| scanline | línea de barrido at first mention, then línea | |
| beam; raster | haz; raster | |
| attribute; cell | atributo; celda | |
| interrupt | interrupción | INT, NMI stay. |
| breakpoint | breakpoint (m.) | Not «punto de interrupción»: it clashes with the Z80 interrupt. |
| reset | reiniciar, reinicio | Not «reset» in prose. **Hard Reset** stays as the name. |
| rewind (tape) | rebobinar, rebobinado | |
| rewind (in time, the **Rewind** feature) | retroceder (en el tiempo) | Never «rebobinar»: that is the tape. |
| loader; fast loading; flash loading | cargador; carga rápida; carga instantánea | The last in prose only; the switch is **Flash loading**. |
| turbo; block | turbo; bloque | |
| mount | insertar | Not «montar» (a PC calque). |
| run (a tape, a disk) | ejecutar; as a subject «al ejecutarla (Run)» | Never the bare English word as a sentence subject. |
| eject | expulsar | |
| file; archive | archivo; archivo comprimido | Not «fichero». |
| cheats; trainer; POKE | trucos; trainer; POKE | |
| quick save; slot | guardado rápido; ranura (hardware), slot (saves) | |
| bookmark (RZX); recording; playback | marcador; grabación; reproducción | |
| Debugger | **Debugger** for the window; depurador in topic headings and the generic sense | Never both in one paragraph. |
| listing; label; dump | listado; etiqueta; volcado | |
| memory page; paged in | página; paginar | |
| Options page | la sección **X** de **Options** | Everywhere: prose, headings, captions. Heading «Sección X»; a link «(ver [Sección X])», with an article «la [sección X]». |
| bank; port; register; stack | banco; puerto; registro; pila | «registro» is only a register (Z80, AY, MMU). |
| log; log file; event log | log (m.); archivo de log; log de eventos | Breakpoint log: log de breakpoints. |
| record (SZX); field; reader | entrada; campo; lector | |
| instruction; routine | instrucción; rutina | |
| step; trace | paso, paso a paso; traza | |
| machine | máquina | |
| host computer | ordenador | Not «equipo». |
| ROM; RAM; firmware | la ROM; la RAM; firmware | Feminine. |
| card; cartridge | tarjeta; cartucho | |
| sound chip; beeper | chip de sonido; beeper | |
| envelope; noise; channel; volume | envolvente; ruido; canal; volumen | |
| sample | muestra; samples | «muestra» in the sound stream, «samples» for digitized sound. |
| hotkey; preset (Modern, Classic) | atajo (de teclado); juego de atajos | Not «preajuste». |
| joystick; gamepad; mouse | joystick; mando; ratón | |
| keyboard; layout | teclado; distribución (de teclado) | |
| window; dialog | ventana; cuadro de diálogo only for the system's dialogs | |
| panel; tab | panel; pestaña | |
| toolbar; status bar; tooltip | barra de herramientas; barra de estado; descripción emergente | |
| right-click menu | menú contextual | Not «menú del clic derecho». |
| check box; tick | casilla; marcar | |
| click; press; drag | haz clic; pulsa; arrastrar | |
| settings; option | ajustes; opción | |
| folder | carpeta | |
| fullscreen; scale; shader | pantalla completa; escala; shader (m.) | |
| the program (Xpeccy+) | Xpeccy+, el emulador | Not «el programa»: that is a Spectrum program. |
| emulation; emulator | emulación; emulador | |
| release; nightly build | versión; compilación nocturna | |
| default | por defecto; predeterminado as an adjective | |
| input lag; flicker | retardo de entrada; parpadeo | Not «latencia». |
| palette; sprite; tile; layer | paleta; sprite; tile; capa | |
| keymap | mapa de teclas | The program's key table; «distribución del teclado» is the system's layout. |
| compositor | compositor de ventanas | The system's compositing window manager. |
| tearing | desgarro (de imagen); desgarrarse | |
| anti-flicker (in prose) | el antiparpadeo | **Anti-flicker** stays as the name. |
| sign of a hex number (`#`, `$`, `0x`, `h`) | marca | «un número sin marca es decimal»; unsigned: «sin signo». |
| another program on the PC | aplicación | «programa» is a Spectrum program. |
| page; chapter (of the manual) | página; parte del manual | «sección» is an Options page. |
| file dialog | ventana de archivos | The emulator's own. |
| F-keys; middle click; gesture | teclas de función; clic con el botón central; gesto | |
| grab (keyboard, mouse) | capturar | |
| tick; dot | estado T; punto | |
| jumper; divMMC | puente; el divMMC (m.) | |
| shadow RAM; core; build | shadow RAM; núcleo; compilación | Development build: compilación de desarrollo. |
| turbo steps; CPU clock | niveles de turbo; frecuencia de CPU | |
| plain logic chips | chips de lógica discreta | |
| soft reset; hard reset (prose) | reinicio suave; reinicio completo | |
| look (View > Display); vkbd skin | aspecto (de la imagen); diseño | |
| side fill; border pictures | relleno lateral; gráficos en el borde | |
| bezel; slope; glass; black rim | carcasa; bisel; cristal; reborde negro | |
| glow; afterglow; ghost; triad; slot mask | resplandor; persistencia; imagen fantasma; tríada; máscara de ranuras | |
| preset (looks); "own" shader, palette | preset (m.); de usuario | Hotkey presets: juego de atajos. |
| input overlay; always on top; slider | superposición de entrada; siempre visible; control deslizante | |
| grayed out | aparece en gris | |
| fast forward; rollback (RZX) | avance rápido; vuelta atrás | Run ahead, Look ahead stay names. |
| game mode; comb pattern; band | modo juego; efecto peine; franja | |
| paging latch; ULA snow | registro de paginación; nieve de la ULA | |
| low/high-pass filter; rising/falling edge | filtro de paso bajo/alto; flanco de subida/de bajada | |
| coupling capacitor; piezo; de-emphasis | condensador de acoplamiento; zumbador piezoeléctrico; deénfasis | |
| driver; scan codes | controlador; códigos de escaneo | |
| set (tapes, disks); side | conjunto; cara | |
| pulse; pilot tone; header | pulso; tono guía; cabecera | |
| edge detection (prose); multi-load; keyboard scan | detección de flancos; multicarga; lectura del teclado | |
| media; head; catalog; trash | soportes; cabezal; catálogo; papelera | |
| folder card; dot commands; flasher | tarjeta de carpeta; comandos de punto; programa de grabación | |
| embedded; linked; carried | incrustado; enlazado; incluido | |
| exit code; headless run | código de salida; ejecución sin ventana | |
| watchpoint; hit; hit count; assertion | punto de vigilancia; visita; número de visitas; aserción | logpoint stays. |
| reset counters | poner a cero | |
| wave box; paper; ink | gráfica de onda; papel; tinta | |
| index hole; gaps (FDD) | orificio índice; huecos entre sectores | |
| blanking; burst; prescaler; offset | borrado; ráfaga; preescalador; desplazamiento | |
| checker (transparent dots) | damero | |
| a machine's own settings | ajustes propios de una máquina | |
| netplay (in prose); netplay server; netplay light | juego en red; servidor de juego en red; indicador de juego en red | **Netplay** stays as the menu name and in headings that are only that name. |
| session; host (noun); to host; guest | sesión; anfitrión; crear una sesión, «mientras eres el anfitrión»; invitado | |
| player; navigator; observer (roles); slot (of a player) | jugador; navegante; espectador; plaza | **Player**, **Navigator**, **Observer** stay as names. Not «observador» (too close to the Debugger's watch, «punto de vigilancia»). |
| join; let in; kick (a guest) | unirse; admitir; echar | Not «expulsar»: that is to eject a tape or disk. |
| link; direct path; relay | conexión; ruta directa; retransmisor | |
| ping; loss (of pings) | ping; pérdida | |
| record (of a frame's presses); final frame; guess | resumen (de pulsaciones); fotograma definitivo; suposición | Not «registro»: that is a register. |
| running frames again (rollback) | volver a ejecutar fotogramas; reejecución de fotogramas | Not «retroceder»: that is **Rewind**; not «vuelta atrás»: that is RZX. |
| delay (the **D** of netplay) | retardo de pulsaciones | Not «retardo de entrada»: that is input lag. |
| resync; machines going apart | resincronización; divergir, divergencia | |
| pointer; marks (netplay); pen | puntero; señales; lápiz | Not «marcas»: «marca» is the sign of a hex number. |
| streaming; stream | retransmitir; retransmisión | |
| overlay (bezel) | overlay (m.) | An overlay of another application (chat): superposición. |
| tally lamp (Sony PVM) | piloto | |
| clipping (sound) | saturación; «se recorta» in prose | |
| half-dots (Crisp Text); e-zine; twin (letter) | medios puntos; revista electrónica; gemela | |
| drive sound | sonido de las disqueteras | **Drive Sound** stays as the menu item. 5.25", 3.5" in prose: «de 5,25"», «de 3,5"»; bare / in a case: suelta / dentro de una caja (not «carcasa»: that is the bezel). |
| the processor clock | la frecuencia de CPU | |
| ghosting; to ghost; phantom keys | pulsaciones fantasma; «aparecen pulsaciones fantasma», «tiene pulsaciones fantasma»; teclas fantasma | **Ghosting** stays as the option's name and the heading. |
| scripts and tools (control port) | scripts y herramientas | **Control port** stays as the name. |
| shared folder (network); Windows shortcut (`.lnk`) | carpeta compartida; acceso directo de Windows | |
| online library; slide show (in prose) | biblioteca en línea; pase de diapositivas, then «el pase» | **Online Library**, **Slide Show** stay as the names. |
| Console | la Console | Feminine; the name stays English. |
| control port (in prose) | puerto de control | |
| typing by letters; keyword (48 BASIC) | letra a letra; palabra clave | |
| boot file; file menu (TR-DOS); Magic button | archivo boot; menú de archivos; botón «mágico» | |
| publisher; later release; inlays | editora; reedición; carátulas | |
| rating; tune; demoscene; demo party | valoración; melodía; demoscene; demoparty | |
| six-button pad; dead zone | mando de seis botones; zona muerta | |
| yes/no setting | ajuste de sí o no | |
| bit rate; buffer; interleave | tasa de bits; búfer; entrelazado | |
