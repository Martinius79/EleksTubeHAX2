# SPDX-License-Identifier: GPL-3.0-or-later
# Embeds the web UI (web/dist/index.html, built by `npm run build` in web/ or by CI) gzip-compressed
# into the app. Without a web build a small fallback page is embedded instead.
idf_component_register(SRCS "webui.c" INCLUDE_DIRS "include")
idf_build_get_property(python PYTHON)

set(web_html "${CMAKE_CURRENT_LIST_DIR}/../../web/dist/index.html")
if(NOT EXISTS "${web_html}")
    message(WARNING "web/dist/index.html missing - embedding the fallback page (build web/ first)")
    set(web_html "${CMAKE_CURRENT_LIST_DIR}/fallback.html")
endif()
set(web_gz "${CMAKE_CURRENT_BINARY_DIR}/index.html.gz")
add_custom_command(OUTPUT "${web_gz}"
                   COMMAND ${python} "${CMAKE_CURRENT_LIST_DIR}/../../tools/gzip_file.py"
                           "${web_html}" "${web_gz}"
                   DEPENDS "${web_html}" "${CMAKE_CURRENT_LIST_DIR}/../../tools/gzip_file.py"
                   VERBATIM)
add_custom_target(webui_gz DEPENDS "${web_gz}")
target_add_binary_data(${COMPONENT_LIB} "${web_gz}" BINARY DEPENDS webui_gz)
