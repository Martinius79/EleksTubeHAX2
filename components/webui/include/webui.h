// SPDX-License-Identifier: GPL-3.0-or-later
// The embedded web UI (P4.6): one gzip-compressed HTML page, served by the REST API component.

#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** The page, gzip-compressed (Content-Encoding: gzip). */
const uint8_t *webui_page(size_t *size);

#ifdef __cplusplus
}
#endif
