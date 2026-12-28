/* Native window producers target the original 224-line picture on GBA.
 * The hardware backend provides 256 scratch entries, with no desktop margins.
 * Include picture.h before the aliases so its enum declarations stay intact.
 */
#ifndef GBA_WINDOW_BOUNDS_H
#define GBA_WINDOW_BOUNDS_H
#include "video/picture.h"
#define LINES_FIRST 0
#define LINES_LAST (SCREEN_LINES - 1)
#endif
