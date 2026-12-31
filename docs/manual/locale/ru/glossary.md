# Glossary and style: Russian

Whoever translates the manual into Russian follows this file. Every name the program shows stays
English, as `docs/manual/README.md` says ("What stays English"); the rules below are for the prose
around it. A term that is not in the table goes into it when it is first translated.

## Style

**Address.** Impersonal by default: «файл открывается через **File > Open...**», «можно нажать F6»,
«нужно включить **X**». «вы» only where a sentence needs a subject («если вы загружали файл
меток...»). Numbered how-to steps may use the imperative («нажмите», «щёлкните»).

**Word order.** Known thing first, new thing last. A menu command or a switch is not the subject
only because the English has it: «**Media > Tape Player** открывает плеер» -> «Плеер открывается
командой **Media > Tape Player**». Things do not say, hold, list or carry: «говорит», «держит»,
«перечисляет», «несёт» are almost always the English verb copied. An English chain joined with ";"
or ":" becomes two sentences. No «является», «данный». Markup as in the English, nothing added.

**Punctuation.** Dash « — » with spaces; en dash in ranges: «10–20 мс». Quotes «ёлочки», inner
„лапки“, none around bold UI names; "..." as the UI names have it. Keep ё.

**Numbers and units.** Decimal comma: «3,5 МГц», «50,08». A space before % and units: «0,1 %»,
«50 Гц», «185 МБ», «5 мс». Thousands with a space outside code from five digits: «65 536», but «6912». Model names as written:
48K, 128K, +2A (Latin K).

**Examples (current -> better).**
- «Заголовок окна говорит **Tape Player - modified**, если с открытия или сохранения ленты блоки записывались...» -> «Если после открытия или сохранения ленты блоки записывали, перемещали или удаляли, в заголовке окна появляется **Tape Player - modified**.»
- «Блок, на котором стоит лента, отмечен, и список держит его на виду, пока лента играет.» -> «Текущий блок выделен; пока лента играет, список прокручивается вслед за ним.»
- «его стрелка перечисляет другие стороны ленты, лежащие рядом» -> «по стрелке открывается список других сторон этой ленты»
- «Те же команды — **Media > Tape Play/Stop** и меню правой кнопки в строке состояния.» -> «Те же команды есть в меню **Media > Tape Play/Stop** и в контекстном меню строки состояния.»
- «ZX Spectrum работает не с круглой скоростью: 48K выдаёт 50,08 кадра в секунду» -> «Частота кадров у ZX Spectrum некруглая: у 48K — 50,08 кадра в секунду, у Pentagon — 48,83.»
- «Поэтому темп подруливается до 0,1%» -> «Поэтому скорость подстраивается в пределах 0,1 %»
- «Метка несёт свою страницу, поэтому `PAGE/` перед ней не пишется» -> «У метки уже есть номер страницы, поэтому `PAGE/` перед ней не нужен»
- «Run сбрасывает машину и запускает на ней программу» -> «При запуске (Run) машина сбрасывается и программа запускается»

## Terms

| English | Russian | Note |
|---|---|---|
| contention, contended memory | торможение; at first mention «торможение процессора (contention)» | Not «задержки доступа к памяти». |
| floating bus; ULA snow | плавающая шина; снег | |
| snapshot | снапшот | |
| screenshot | скриншот | Not «снимок экрана», not «снимок» (too close to snapshot). |
| tape; tape image; tape recorder | лента; образ ленты; магнитофон | «кассета» only for the physical object. |
| image (file) | образ | A picture is «изображение». |
| disk; floppy disk; hard disk | диск; дискета; жёсткий диск | «дискета» where a floppy is set against HDD or SD. Not «винт». |
| drive | дисковод | Not «привод» (reads as a CD drive). |
| frame; border | кадр; бордюр | Not «рамка». |
| T-state | такт; «T» only after a number (224 T) | Not «цикл»: that is an M-cycle. |
| timings | тайминги | |
| scanline | строка растра at first mention in a section, then строка | |
| beam; raster | луч; растр | |
| attribute; 8x8 cell | атрибут; знакоместо | |
| interrupt | прерывание | INT, NMI stay. |
| reset; hard reset (in prose); soft reset | сброс; полный сброс; мягкий сброс | Not «жёсткий сброс». **Hard Reset** stays as the name. |
| frame interrupt; refresh address | кадровое прерывание; адрес регенерации | |
| rewind (tape) | перемотка, перемотать | |
| rewind (in time, the **Rewind** feature) | откат, откатить | Never «перемотка»: that is the tape. |
| loader; turbo loader | загрузчик; турбозагрузчик | |
| fast loading; flash loading | быстрая загрузка; мгновенная загрузка | The second in prose only; the switch is **Flash loading**. |
| edge detection (in prose); auto play | определение фронтов; автоматический пуск ленты | **Edge detection**, **Auto play / stop** stay as names and headings. |
| turbo; block (tape) | турбо; блок | |
| tape set; multi-load | комплект; подгрузка | |
| mount | вставить | «подключить» only for memory pages. |
| run (a tape, a disk) | запустить; as a subject «запуск (Run)», «при запуске (Run)» | Never the bare English word as a sentence subject. |
| eject; side; archive | извлечь; сторона; архив | |
| cheats; trainer; POKE | читы; трейнер; POKE | |
| quick save; slot | быстрое сохранение; слот | |
| bookmark (RZX); recording; playback | закладка; запись; воспроизведение | |
| Debugger | **Debugger** for the window; отладчик in topic headings and the generic sense | Never both in one paragraph. |
| breakpoint; watch | точка останова; наблюдение, следить | Not «бряк». |
| listing; disassembler | листинг; дизассемблер | «дизассемблер» for the panel as a tool. |
| hit; fire (a breakpoint); logpoint | попадание; срабатывать; точка журнала | |
| watchpoint (DeZog); watched ports | точка наблюдения; отслеживаемые порты | |
| event log; breakpoint log | журнал событий; журнал точек останова | |
| session (.xdbg); debug session (DeZog) | сессия; сеанс отладки | |
| span; timing (measured) | интервал; замер времени | |
| statement (DB, DW); global condition | директива; глобальное условие | |
| CPU address; the CPU (in prose); IFF1, IFF2 | процессорный адрес; процессор; триггеры прерываний | |
| sprite pattern; tilemap cell; bitmap screen | паттерн; ячейка; растровый экран | «знакоместо» only on the ZX screen. |
| gaps; burst (DMA); pager | промежутки; пакет; диспетчер страниц | |
| label; dump | метка; дамп | |
| memory page; paged in | страница; подключить страницу, подключена | |
| Options page | раздел **X** окна **Options** | Everywhere: prose, headings, captions. «страница» is a memory page. |
| bank; port; register; stack | банк; порт; регистр; стек | |
| instruction; opcode | команда; код операции | |
| routine; subroutine | процедура (процедура ПЗУ); подпрограмма | «подпрограмма» for a CALLed one. |
| step; trace | шаг, пошагово; трассировка | |
| hex; decimal; heat map | шестнадцатеричный; десятичный; тепловая карта | |
| machine | машина | The emulated Spectrum; one word throughout. |
| host computer | компьютер | Strict split: машина is the Spectrum, компьютер the PC. |
| model | модель | |
| ROM; RAM | ПЗУ; ОЗУ | In prose. The program's names as it shows them (ROM set, 128K RAM). |
| ROM image; firmware | образ ПЗУ; прошивка | |
| CMOS, NVRAM | CMOS, NVRAM | |
| FDC; clock chip; board issue | контроллер дисковода; микросхема часов; ревизия платы | |
| skin; embedded | скин; встроенный | |
| reader, writer (of a format) | программа, читающая (записывающая) файл | |
| SD card; cartridge | карта, SD-карта; картридж | |
| sound chip; beeper | звуковой чип; бипер | AY, YM by name. |
| channel, voice (PSG); envelope; noise; tone; volume | канал; огибающая; шум; тон; громкость | |
| DAC; PWM; low-pass, high-pass filter | ЦАП; ШИМ; ФНЧ, ФВЧ | |
| rising, falling edge; ring; how sharp (filter) | фронт, спад; резонанс; добротность | |
| coupling capacitor; piezo sounder; de-emphasis | разделительный конденсатор; пьезоизлучатель; компенсация предыскажений | |
| FM engine; square wave; wave box | FM-синтезатор; меандр; осциллограмма | |
| sound waiting to be played; pace; steer | звук в очереди; темп; подстраивать | |
| sample rate; sample | частота дискретизации; отсчёт; сэмпл | «отсчёт» in the sound stream, «сэмпл» for digitized sound (DAC, General Sound). |
| keyboard; key; Space (key) | клавиатура; клавиша; Пробел | |
| keymap; keyboard layout | карта клавиш; раскладка | Keymap: the program's table of which PC key presses which Spectrum key. «раскладка» only for the system's (Cyrillic, US) or a machine's own layout. |
| ghosting; to ghost; phantom keys | фантомные нажатия; «фантомные нажатия возникают (бывают)»; фантомные клавиши | **Ghosting** stays as the name and the heading. |
| lock keys; PC mouse | клавиши Lock; мышь компьютера | |
| hotkey | горячая клавиша; сочетание клавиш | The second for a combination. |
| preset (Modern, Classic) | набор | |
| joystick; gamepad; mouse | джойстик; геймпад; мышь | |
| window; dialog; panel; tab | окно; окно; панель; вкладка | |
| toolbar; status bar; tooltip | панель инструментов; строка состояния; подсказка | «всплывающая подсказка» also fine. |
| menu item; right-click menu | пункт; контекстное меню | Not «меню правой кнопки», except as an index synonym. |
| application menu; display (View submenu); always on top | меню приложения; отображение; поверх всех окон | |
| grayed out | недоступно | |
| check box | флажок; включить **X**, отметить **X** | Not «галочка». |
| click; drag | щёлкнуть, щелчок; перетащить | Not «кликнуть». |
| settings; settings folder | настройки; папка настроек | |
| option (command line) | параметр | Not «опция». |
| folder | папка | «каталог» only for a disk's own structure (TR-DOS catalog, FAT directory). |
| Writing to a folder | heading «Запись в папку»; the window **Writing to a folder** | Index terms that name the window stay English. |
| fullscreen; scale; shader | полноэкранный режим; масштаб; шейдер | |
| picture (what the emulator shows) | изображение; экран for the Spectrum's own screen | Not «картинка». |
| the program (Xpeccy+) | Xpeccy+, эмулятор | Not «программа»: that is a Spectrum program. |
| emulation; emulator | эмуляция; эмулятор | |
| release; nightly build; update | релиз; ночная сборка; обновление | Not «выпуск». A release of a game is «версия игры». |
| page, chapter of the manual; Under the Hood | глава; часть «Под капотом» | Not «страница»: that is a memory page. |
| development build | ночная сборка; in the index «сборка Development» | Not «сборка разработки». |
| Apple silicon | Mac с чипом Apple | As Apple writes it in Russian. |
| operating system's own windows and buttons | as the system shows them in Russian: **Системные настройки > Конфиденциальность и безопасность**, папка «Программы», программа «Командная строка» | Bold where the English is bold. |
| compositor | композитный менеджер | Never «композитор». |
| sign (on the picture: recording, pause, speed) | значок | Not «знак». |
| notice (on the picture); light (status bar) | сообщение; индикатор | |
| progress bar | полоса прогресса | |
| default | по умолчанию | Not «изначально» (reads as "at first"). |
| input lag; flicker; tearing | задержка ввода; мерцание; разрывы | |
| anti-flicker (in prose) | подавление мерцания | **Anti-flicker** stays as the name. |
| fast mode; fast forward; slow motion (in prose) | быстрый режим; ускорение; замедление | **Fast Mode**, **Fast Forward**, **Slow Motion** stay as names. |
| palette; sprite; tile; layer | палитра; спрайт; тайл; слой | |
| pixel; dot (timing); multicolor | пиксель; точка; мультиколор | |
| sign (of a hex number: `#`, `$`, `0x`, `h`) | признак; «число без признака — десятичное» | Not «знак»: «без знака» is unsigned. |
| netplay (in prose); netplay server; netplay light | сетевая игра; сервер сетевой игры; индикатор сетевой игры | **Netplay** stays as the menu name and in headings that are only that name. |
| session; host (noun); to host; guest | сессия; хост; создать (проводить) сессию; гость | |
| player; navigator; observer (roles) | игрок; штурман; зритель | **Player**, **Navigator**, **Observer** stay as names. Not «наблюдатель» (a watch is «наблюдение»). |
| join; let in; kick (a guest) | подключиться; впустить; исключить | |
| link; direct path; relay | соединение; прямой путь, прямое соединение; ретранслятор | |
| ping; loss (of pings) | пинг; потери | |
| record (of a frame's presses); final frame; guess | сводка нажатий; окончательный кадр; догадка | Not «запись»: that is a recording. |
| running frames again (rollback) | повторный прогон кадров | Not «откат»: that is the **Rewind** feature. |
| delay (the **D** of netplay) | задержка нажатий | Not «задержка ввода»: that is input lag. |
| resync; machines going apart | ресинхронизация; расхождение | |
| pointer; marks (netplay) | указатель; пометки | |
| overlay (bezel) | оверлей | |
| half-dots (Crisp Text) | полуточки | |
| clipping (sound) | клиппинг; «обрезается» in prose | |
| streaming; stream | трансляция; транслировать | Not «стрим». |
| scripts and tools (control port) | скрипты и утилиты | |
| shared folder (network); Windows shortcut | общая папка; ярлык Windows | |
| Online library (in prose) | онлайн-библиотека | **Online Library** stays as the name. |
| slide show; the show; tune | слайд-шоу; показ; мелодия | **Slide Show** stays as the name. |
| demoscene; demo party; rating | демосцена; демопати; оценка | |
| Console | Console (feminine: «Console открыта») | Stays English. |
| control port (in prose) | порт управления | |
| boot file; file menu (TR-DOS) | файл boot; меню файлов | |
| typing by letters; keyword (48 BASIC) | набирать по буквам; ключевое слово | |
| six-button pad; bumper; receiver | шестикнопочный геймпад; бампер; приёмник | |
| core (ZX Spectrum Next); checksum | ядро; контрольная сумма | |
