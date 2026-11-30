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
«50 Гц», «185 МБ», «5 мс». Thousands with a space outside code: «65 536». Model names as written:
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
| reset; hard reset (in prose) | сброс; полный сброс | Not «жёсткий сброс». **Hard Reset** stays as the name. |
| rewind (tape) | перемотка, перемотать | |
| rewind (in time, the **Rewind** feature) | откат, откатить | Never «перемотка»: that is the tape. |
| loader; turbo loader | загрузчик; турбозагрузчик | |
| fast loading; flash loading | быстрая загрузка; мгновенная загрузка | The second in prose only; the switch is **Flash loading**. |
| turbo; block (tape) | турбо; блок | |
| mount | вставить | «подключить» only for memory pages. |
| run (a tape, a disk) | запустить; as a subject «запуск (Run)», «при запуске (Run)» | Never the bare English word as a sentence subject. |
| eject; side; archive | извлечь; сторона; архив | |
| cheats; trainer; POKE | читы; трейнер; POKE | |
| quick save; slot | быстрое сохранение; слот | |
| bookmark (RZX); recording; playback | закладка; запись; воспроизведение | |
| Debugger | **Debugger** for the window; отладчик in topic headings and the generic sense | Never both in one paragraph. |
| breakpoint; watch | точка останова; наблюдение, следить | Not «бряк». |
| listing; disassembler | листинг; дизассемблер | «дизассемблер» for the panel as a tool. |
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
| SD card; cartridge | карта, SD-карта; картридж | |
| sound chip; beeper | звуковой чип; бипер | AY, YM by name. |
| channel; envelope; noise; tone; volume | канал; огибающая; шум; тон; громкость | |
| sample rate; sample | частота дискретизации; отсчёт; сэмпл | «отсчёт» in the sound stream, «сэмпл» for digitized sound (DAC, General Sound). |
| keyboard; key; layout | клавиатура; клавиша; раскладка | |
| hotkey | горячая клавиша; сочетание клавиш | The second for a combination. |
| preset (Modern, Classic) | набор | |
| joystick; gamepad; mouse | джойстик; геймпад; мышь | |
| window; dialog; panel; tab | окно; окно; панель; вкладка | |
| toolbar; status bar; tooltip | панель инструментов; строка состояния; подсказка | «всплывающая подсказка» also fine. |
| menu item; right-click menu | пункт; контекстное меню | Not «меню правой кнопки». |
| check box | флажок; включить **X**, отметить **X** | Not «галочка». |
| click; drag | щёлкнуть, щелчок; перетащить | Not «кликнуть». |
| settings; settings folder | настройки; папка настроек | |
| option (command line) | параметр | Not «опция». |
| folder | папка | «каталог» only for a TR-DOS catalog. |
| fullscreen; scale; shader | полноэкранный режим; масштаб; шейдер | |
| picture (what the emulator shows) | изображение; экран for the Spectrum's own screen | Not «картинка». |
| the program (Xpeccy+) | Xpeccy+, эмулятор | Not «программа»: that is a Spectrum program. |
| emulation; emulator | эмуляция; эмулятор | |
| release; nightly build; update | релиз; ночная сборка; обновление | Not «выпуск». |
| development build | ночная сборка; in the index «сборка Development» | Not «сборка разработки». |
| Apple silicon | Mac с чипом Apple | As Apple writes it in Russian. |
| operating system's own windows and buttons | as the system shows them in Russian: **Системные настройки > Конфиденциальность и безопасность**, папка «Программы» | Bold where the English is bold. |
| sign (on the picture: recording, pause, speed) | значок | Not «знак». |
| progress bar | полоса прогресса | |
| default | по умолчанию | Not «изначально» (reads as "at first"). |
| input lag; flicker | задержка ввода; мерцание | |
| palette; sprite; tile; layer | палитра; спрайт; тайл; слой | |
| pixel; dot (timing); multicolor | пиксель; точка; мультиколор | |
