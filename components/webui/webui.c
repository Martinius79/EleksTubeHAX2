// SPDX-License-Identifier: GPL-3.0-or-later
// Access to the embedded web UI, see webui.h.

#include "webui.h"

extern const uint8_t webui_gz_start[] asm("_binary_index_html_gz_start");
extern const uint8_t webui_gz_end[] asm("_binary_index_html_gz_end");

const uint8_t *webui_page(size_t *size)
{
    *size = (size_t)(webui_gz_end - webui_gz_start);
    return webui_gz_start;
}
