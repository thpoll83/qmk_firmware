/* Copyright 2019
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 2 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

#pragma once

// Include the active variant's main header so sources that reach us through
// QMK_KEYBOARD_H (poly_keymap.c) see the variant definitions.
#if defined(KEYBOARD_polykybd_split72)
#    include "split72/split72.h"
#elif defined(KEYBOARD_polykybd_split42)
// split42 was formerly named "corne42" (renamed 2026-06; same 42-key hardware).
#    include "split42/split42.h"
#else
#    error "Unknown polykybd variant — expected KEYBOARD_polykybd_split72 or _split42"
#endif

