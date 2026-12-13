/* SPDX-License-Identifier: GPL-3.0-only */
/* An example of a build's own display names (firmware/src/fr_names.h), for tests/py/test_names_hook.py: TYPE 0, 3 and
 * 6, the factory presets F01, F04 and F20, the first variant and the wordmark renamed, everything else as it is. */
#ifndef NAMES_EXAMPLE_H
#define NAMES_EXAMPLE_H
#define FR_NAMES_TYPE [0] = "TONE", [3] = "FOUR", [6] = "SIX"
#define FR_NAMES_TYPE_LONG [0] = "TYPE ONE", [3] = "TYPE FOUR", [6] = "TYPE SIX"
#define FR_NAMES_PRESET [0] = "FIRST", [3] = "FOURTH", [19] = "TWENTIETH"
#define FR_NAMES_PRESET_X [0] = "VARIANT A"
#define FR_NAMES_MARK "EXAMPLE"
#endif
