zlib 1.3.1 (https://github.com/madler/zlib, tag v1.3.1), unmodified sources, license in LICENSE (zlib license).

Why it is here: the host test build (`Makefile.host`, shared) cannot link `-lz`, and the save container needs **zlib's own
deflate level 6** so that an unedited slot is rebuilt byte for byte. The files are compiled as C++
by the wrappers `game/src/zlib_*.cpp` (one translation unit each) with `Z_PREFIX` (`game/include/game/zlib_api.h`), so every
symbol is `z_...` and cannot clash with the libz that libcurl links on the Switch. Use `game/zlib_api.h`, never `zlib.h`.
