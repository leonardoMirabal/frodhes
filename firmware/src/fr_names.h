/* SPDX-License-Identifier: GPL-3.0-only */
/* A build's own display names: a build that defines FR_NAMES_H (the path of its header, -DFR_NAMES_H="names.h")
 * shows its own TYPE, factory preset and wordmark texts; the sound, the ids, the stored values (presets, settings,
 * state, CC 79 / 80, program changes) and every other build are unchanged (none of them defines it: the tables and the
 * image as they were). The header defines any of these; each is a list of designated initializers, [index] = "text",
 * appended to the table's own (the later initializer wins, so only the names it lists change):
 *
 *   FR_NAMES_TYPE        params.c N_TYPE, by TYPE id (the 4-character forms: cards, the user presets' autoname)
 *   FR_NAMES_TYPE_LONG   params.c N_TYPE_LONG, plugin/ui/frui_params.h FRN_TYPE, the plugin's TYPE parameter text
 *   FR_NAMES_PRESET      presets.c PR_FNAME, by index (F01 = 0; up to 10 characters: the header shows 14)
 *   FR_NAMES_PRESET_X    the plugin's variant presets (plugin/src/slot_bridge.h, by index: the plugin's F20 = 0)
 *   FR_NAMES_MARK        the window's wordmark (plugin/ui/frui.c) and the plugin's name for no preset ("FRODHES")
 *
 * e.g. #define FR_NAMES_TYPE_LONG [3] = "BELL", [6] = "REED"     (TYPE 3 and 6 renamed, the rest as they are)
 * A wrong index fails the table's size check (params.c, presets.c: one name per TYPE / preset). Included by params.c,
 * presets.c, plugin/ui/frui_params.h, plugin/src/frodhes_clap.c and plugin/src/slot_bridge.h. */
#ifndef FR_NAMES_INC
#define FR_NAMES_INC
#ifdef FR_NAMES_H
#include FR_NAMES_H
#pragma GCC diagnostic ignored "-Woverride-init"   /* (the later initializer is the point: gcc / clang -Wextra) */
#endif
#ifndef FR_NAMES_TYPE
#define FR_NAMES_TYPE
#endif
#ifndef FR_NAMES_TYPE_LONG
#define FR_NAMES_TYPE_LONG
#endif
#ifndef FR_NAMES_PRESET
#define FR_NAMES_PRESET
#endif
#ifndef FR_NAMES_MARK
#define FR_NAMES_MARK "FRODHES"
#endif
#endif
