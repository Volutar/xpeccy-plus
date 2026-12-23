# TSConf line time bench

`tsuline-bench` runs `src/libxpeccy/video/tsu_line.c` over 600 random scenes (`scene.h`): 40
lines in a row of sprites and tiles, in every video mode and window, with the cpu taking DRAM
cycles at random or evenly. About one line in four has more on it than there is time for, and
one in ten starts with what the line before left.

`expected.txt` is not the module's own output. It is the sums of the dots the zx-evo Verilog
(TSConf, `pentevo/fpga/current` after 2023-07-06, with `XTR_FEAT` for the wide window) puts
out for the same scenes, compiled with Yosys CXXRTL. A sum that moves is a mistake here:
never bless it.
