#ifndef TILESWAP_H
#define TILESWAP_H

#include <stdbool.h>
#include <stdint.h>

// Change Tileset (282) data written by export_tilesets.py from YOUR copy:
//   <dir>tilesets/tileset_<id>.bin          8192 little-endian u16 flags
//   <dir>tilesets/tileset_<id>_sheets.txt   9 sheet names ('-' = empty),
//                                           already in the engine's slot order
#define TILESWAP_FLAGS 8192
#define TILESWAP_SHEETS 9

// Reads both files and checks every named <dir>tilesets/<name>.t3x exists. Leaves the outputs untouched and returns false if
// either file is missing or the wrong size, so the caller keeps the
// current tileset.
bool tileswapRead(const char *dir, int tilesetId, uint16_t *flags,
                  char names[TILESWAP_SHEETS][64]);

#endif
