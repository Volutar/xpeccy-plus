# Glossary and style: Ukrainian

Whoever translates the manual into Ukrainian follows this file. Every name the program shows stays
English, as `docs/manual/README.md` says ("What stays English"); the rules below are for the prose
around it. A term that is not in the table goes into it when it is first translated.

## Style

**Address.** Impersonal by default. The native impersonal reads better than the «-ся» passive:
«файл відкрито», «стрічку вставлено», «можна натиснути F6», «треба ввімкнути **X**». «ви» only where
a sentence needs a subject. Numbered how-to steps may use the imperative («натисніть», «клацніть»).

**Word order.** Known thing first, new thing last. A menu command or a switch is not the subject
only because the English has it. Things do not say, give, hold, list or carry: «каже», «дає»,
«тримає», «перелічує», «несе» are almost always the English verb copied. An English chain joined
with ";" or ":" becomes two sentences. No agent passive («відкривається програмою»). Markup as in
the English, nothing added.

**Punctuation.** Dash « — » with spaces; en dash in ranges: «10–20 мс». Quotes «ялинки», inner
„лапки“, none around bold UI names; "..." as the UI names have it. Apostrophe: ASCII ' (пам'ять).

**Numbers and units.** Decimal comma: «3,5 МГц», «2,2». A space before % and units: «0,1 %»,
«50 Гц», «185 МБ», «5 мс». Thousands with a space outside code: «65 536». Model names as written:
48K, 128K (Latin K).

**Examples (current -> better).**
- «Заголовок вікна показує **Tape Player - modified**, якщо відтоді, як стрічку відкрито чи збережено, блоки записували...» -> «Якщо після відкриття чи збереження стрічки блоки записували, переміщували чи видаляли, у заголовку вікна з'являється **Tape Player - modified**.»
- «Блок, на якому стоїть стрічка, позначено, і список тримає його на виду» -> «Поточний блок виділено; під час відтворення список прокручується за ним.»
- «тоді стовпець **Info** каже **stop the tape**» -> «тоді в стовпці **Info** написано **stop the tape**»
- «Поки триває запис, про це каже знак, що блимає у верхньому правому куті» -> «Під час запису у верхньому правому куті блимає знак.»
- «Мітка несе свою сторінку, тож `PAGE/` перед нею не ставлять» -> «Мітка вже містить номер сторінки, тому `PAGE/` перед нею не потрібен»
- «ZX Spectrum працює не з круглою швидкістю: 48K робить 50,08 кадру на секунду» -> «Частота кадрів ZX Spectrum некругла: у 48K — 50,08 кадру на секунду, у Pentagon — 48,83.»
- «Пауза нічого не відкидає: те, що чекає, — це те, що йде далі.» -> «Пауза нічого не відкидає: після неї звучить саме те, що чекало в черзі.»
- «Стрічку, відкриту там, лише підключено» -> «Стрічка, відкрита там, лише вставляється»

## Terms

| English | Ukrainian | Note |
|---|---|---|
| contention, contended memory | гальмування; at first mention «гальмування процесора (contention)» | Not «конкуренція за пам'ять» (a calque). |
| floating bus; ULA snow | плаваюча шина; сніг | «сніг» in quotes at first mention only. |
| snapshot | снапшот | |
| screenshot | скриншот | Not «знімок екрана», not «знімок» (too close to snapshot). |
| tape; tape image; tape recorder | стрічка; образ стрічки; магнітофон | «касета» only for the physical object. |
| image (file) | образ | A picture is «зображення». |
| disk; floppy disk | диск; дискета | |
| drive | дисковод | |
| frame; border | кадр; бордюр | |
| T-state | такт; «T» only after a number (224 T) | |
| timings | таймінги | |
| scanline | рядок растра at first mention in a section, then рядок | |
| beam; raster | промінь; растр | |
| attribute; 8x8 cell | атрибут; знакомісце | |
| interrupt | переривання | INT, NMI stay. |
| reset; hard reset (in prose) | скидання, скинути; повне скидання | **Hard Reset** stays as the name. |
| rewind (tape) | перемотування | |
| rewind (in time, the **Rewind** feature) | відкат, відкотити | Never «перемотування»: that is the tape. |
| loader | завантажувач | |
| fast loading; flash loading | швидке завантаження; миттєве завантаження | The second in prose only; the switch is **Flash loading**. |
| block (tape) | блок | |
| mount | вставити; as a subject «вставлення (Mount)» | «підключити» only for memory pages; not «змонтувати». |
| run (a tape, a disk) | запустити; as a subject «запуск (Run)», «під час запуску (Run)» | Never the bare English word as a sentence subject. |
| eject | вийняти | |
| cheats; trainer; POKE | чити; трейнер; POKE | |
| quick save; slot | швидке збереження; слот | «слот» for a card slot too; not «гніздо». |
| bookmark (RZX) | закладка | |
| Debugger | **Debugger** for the window; налагоджувач in topic headings and the generic sense | Never both in one paragraph. Not «зневаджувач». |
| breakpoint | точка зупинки | |
| listing; label; dump | лістинг; мітка; дамп | |
| memory page; paged in | сторінка; підключити сторінку, підключена | |
| Options page | розділ **X** вікна **Options** | Everywhere: prose, headings, captions. «сторінка» is a memory page. |
| bank; port; register; stack | банк; порт; регістр; стек | |
| instruction | команда | Not «інструкція». A menu command is also «команда»; context tells them apart. |
| routine; subroutine | процедура (процедура ПЗП); підпрограма | «підпрограма» for a CALLed one. |
| step; trace | крок, покроково; трасування | |
| hex; decimal | шістнадцятковий; десятковий | |
| machine | машина | The emulated Spectrum; one word throughout. |
| host computer | комп'ютер | Strict split: машина is the Spectrum, комп'ютер the PC. |
| ROM; RAM | ПЗП; ОЗП | In prose. The program's names as it shows them (ROM set, 128K RAM). |
| ROM image; firmware | образ ПЗП; прошивка | |
| SD card; cartridge | картка, SD-картка; картридж | Not «карта» (a map). |
| sound chip; beeper | звуковий чип; біпер | AY, YM by name. |
| channel; envelope; noise; volume | канал; обвідна; шум; гучність | |
| sample | відлік; семпл | «відлік» in the sound stream, «семпл» for digitized sound. |
| keyboard; key; layout | клавіатура; клавіша; розкладка | |
| hotkey | гаряча клавіша | |
| preset (Modern, Classic) | набір | |
| joystick; gamepad; mouse | джойстик; геймпад; миша | |
| window; dialog | вікно | Not «діалог»: «вікно відкриття файлу», not «файловий діалог». |
| panel; tab | панель; вкладка | |
| toolbar; status bar; tooltip | панель інструментів; рядок стану; підказка | |
| right-click menu | контекстне меню | Not «меню правої кнопки». |
| check box | прапорець; позначити **X**, увімкнути **X** | |
| click; drag | клацнути, клацання; перетягнути | |
| settings; option | налаштування; параметр | Not «опція». |
| folder | папка | Not «тека»: Windows says «папка». |
| fullscreen; scale; shader | повноекранний режим; масштаб; шейдер | |
| picture (what the emulator shows) | зображення; екран for the Spectrum's own screen | |
| the program (Xpeccy+) | Xpeccy+, емулятор | Not «програма»: that is a Spectrum program. |
| emulation; emulator | емуляція, емулювати; емулятор | |
| release; nightly build | реліз; нічна збірка | Not «випуск». |
| development build | нічна збірка in prose (it is the same build); «збірка розробки» only as an index term | |
| rollback (RZX) | відкат, робити відкат | As for **Rewind**. |
| progress bar | смуга прогресу | |
| screen capture (index alias) | знімок екрана | Only as a see-alias in the index, where a reader may look for it; prose says скриншот. |
| macOS's own names | «Програми» (Applications), **Системні параметри > Приватність і безпека**, **Все одно відкрити** | As Apple's Ukrainian macOS has them (support.apple.com/uk-ua/102445). |
| default | за замовчуванням | Not «типово»; never «по замовчуванню». |
| input lag; flicker | затримка введення; мерехтіння | |
| palette; sprite; tile; layer | палітра; спрайт; тайл; шар | |
| fixed point | фіксована кома | |
| keymap | карта клавіш | The program's key table; «розкладка» is the system's layout. |
| compositor | композитний менеджер | The system's compositing window manager. |
| sign (of a hex number: `#`, `$`, `0x`, `h`) | ознака; «число без ознаки — десяткове» | Not «знак», not «префікс». Unsigned stays «беззнаковий», «без знака». |
| sign (on the picture: recording, pause, speed) | знак | |
| chapter of the manual; page; Under the Hood | розділ; сторінка; частина «Під капотом» | |
| side fill; input overlay (in prose) | бічне заповнення; індикація введення | **Side Fill**, **Input Overlay** stay as names. |
| run ahead (in prose) | забігання наперед | **Run ahead**, **Look ahead** stay as names. |
| anti-flicker (in prose) | усунення мерехтіння | **Anti-flicker** stays as the name. |
| fast mode; fast forward; slow motion (in prose) | швидкий режим; прискорення; сповільнення | **Fast Mode**, **Fast Forward**, **Slow Motion** stay as names. |
| look (Display); tube looks; bezel; cabinet | ефект; ефекти кінескопа; корпус монітора; корпус | |
| triad; tearing; skin (keyboard) | тріада; розриви; скін | |
| chip; clock chip | чип; мікросхема годинника | «звуковий чип»; the clock is always «мікросхема годинника». |
| CPU (in prose); plain logic; shadow RAM | процесор; розсипна логіка; тіньовий ОЗП | ПЗП, ОЗП are masculine. |
| gate array; refresh (DRAM); paging latch | вентильна матриця (gate array); регенерація; засувка перемикання сторінок | «засувка» for any latch. |
| offset (in a page); offset (palette, scroll, DC) | зміщення; зсув | |
| hit (breakpoint); hit count | влучання; лічильник влучань | A breakpoint «спрацьовує». |
| logpoint; watchpoint; span | точка журналу; точка спостереження; проміжок | |
| event log; session (.xdbg) | журнал подій; сеанс | |
| view (DUMP: CPU, RAM...); readout | режим; поле координат, дані під вказівником | |
| sprite pattern; fill pattern | патерн; шаблон | |
| bitmap screen (TSConf); pager; FLASH | растровий екран; диспетчер сторінок; блимання | |
| DMA: destination, burst, transfer; blanking | приймач, пакет, пересилання; гасіння | |
| DAC; PWM; low-pass, high-pass filter | ЦАП; ШІМ; ФНЧ, ФВЧ | |
| coupling capacitor; piezo sounder; wave box; FM engine | розділовий конденсатор; п'єзовипромінювач; осцилограма; FM-синтез | |
| file dialog; open, save dialog | вікно вибору файлу; вікно відкриття файлу, вікно збереження | |
| tape set; multi-load; pulse; pilot tone | комплект; дозавантаження; імпульс; пілот-тон | |
| edge loop; keyboard scan | цикл очікування фронту; опитування клавіатури | |
| folder card; folder disk; Writing to a folder (heading) | картка-папка; диск-папка; «Запис у папку» | The window **Writing to a folder** stays English. |
| jumper; flasher; dot commands | перемичка; програма-прошивальник; команди з крапкою | |
| fingerprint; file table (FAT); directory entry | відбиток; таблиця розміщення файлів (FAT), then таблиця FAT; запис каталогу | |
| record (SZX); creator block; collection (Next) | запис; блок творця; колекція | |
| SkoolKit control file; file-name template key | файл керування SkoolKit; ключ | |
| always on top; recent files; favorites | поверх усіх вікон; останні файли; вибране | |
| pointer (mouse); lock keys; grayed out | вказівник; клавіші фіксації; неактивний | |
| slider; gear (button) | повзунок; шестерня | |
| another program on the computer; release of a game | застосунок; версія гри | «реліз» is a release of Xpeccy+. |
| timing (index term) | відлік часу | |
| Command Prompt (Windows) | «Командний рядок» | As Windows names it in Ukrainian. |
| netplay (in prose); netplay server; netplay light | мережева гра; сервер мережевої гри; індикатор мережевої гри | **Netplay** stays as the menu name and in headings that are only that name. |
| session (netplay); host (noun); to host; guest | сесія; хост; створити сесію, «поки ви хост»; гість | «сеанс» is the Debugger's (.xdbg, DeZog). |
| player; navigator; observer (roles); slot (of a player) | гравець; штурман; глядач; слот | **Player**, **Navigator**, **Observer** stay as names. Not «спостерігач»: that is the watchpoint. |
| join; let in; kick (a guest) | приєднатися; впустити; виключити | |
| link; direct path; relay | з'єднання; прямий шлях; ретранслятор | |
| ping; loss (of pings) | пінг; втрати | |
| record (of a frame's presses); final frame; guess | зведення (натискань); остаточний кадр; здогад | Not «запис»: that is a recording. |
| running frames again (rollback) | повторний прогін кадрів; «заново проганяє кадри» | Not «відкат»: that is **Rewind**. |
| delay (the **D** of netplay) | затримка натискань | Not «затримка введення»: that is input lag. |
| resync; machines going apart | ресинхронізація; розходження, «машини розійшлися» | |
| pointer; marks (netplay) | вказівник; позначки | |
| streaming; stream | трансляція; транслювати | Not «стрім». |
| overlay (bezel) | оверлей | |
| half-dots (Crisp Text); e-zine | напівточки; електронний журнал | |
| clipping (sound) | кліпінг; «обрізається» in prose | |
| 5.25", 3.5" drive (in prose) | 5,25-дюймовий, 3,5-дюймовий дисковод | UI names (**5.25" bare**) stay. |
| ghosting; phantom keys (index) | фантомні натискання; фантомні клавіші | **Ghosting** stays as the option's name, the heading too. A machine ghosts: «у неї бувають фантомні натискання». |
| control port (in prose); scripts and tools | порт керування; скрипти та інструменти | **Control port** stays as the name. |
| shared folder (network) | спільна мережева папка | |
| online library; slide show (in prose) | онлайн-бібліотека; слайд-шоу, «показ» for a running show | **Online Library**, **Slide Show** stay as the names. |
| tune; rating; votes | мелодія; оцінка; голоси | |
| demoscene; demo party | демосцена; демопаті | |
| typing by letters; keyword (48 BASIC) | набір літера за літерою; ключове слово | |
| file menu (TR-DOS); Magic button | меню файлів; кнопка Magic | |
| six-button pad; left, right bumper; dead zone | шестикнопковий геймпад; лівий, правий бампер; мертва зона | |
| core (ZX Spectrum Next); checksum | ядро; контрольна сума | |
| sample rate; bit rate | частота дискретизації; бітрейт | |
| yes/no setting | налаштування «так/ні» | |
