// SPDX-License-Identifier: GPL-3.0-or-later
// Firmware update from GitHub Releases (P5.2, D-027): reads the release's manifest.json, compares
// versions, downloads the app image of this variant into the other slot through the ota
// component (same checks and rollback as an upload) and verifies its SHA-256.

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define UPDATE_PROJECT          "elekstubehax2"
#define UPDATE_DEFAULT_REPO     "Martinius79/EleksTubeHAX2"
#define UPDATE_CHECK_INTERVAL_S (24 * 3600)
#define UPDATE_FIRST_CHECK_S    300 // not before the firmware has run this long
#define UPDATE_NIGHT_FROM       2   // automatic installs only between 02:00 ...
#define UPDATE_NIGHT_TO         5   // ... and 05:00 local time

// --- pure (host-tested) ----------------------------------------------------------------------

typedef enum {
    UPDATE_OLDER = -1, // the candidate is older than the running firmware
    UPDATE_SAME = 0,
    UPDATE_NEWER = 1,
    UPDATE_UNKNOWN = 2, // a version is no release version (e.g. a development build)
} update_cmp_t;

/**
 * Compare release versions as written by `git describe`: "v1.2.3", "v1.2.3-rc1" (pre-release,
 * older than v1.2.3), "v1.2.3-4-gabc1234" (4 commits after the tag, newer than v1.2.3), each
 * optionally followed by "-dirty". Returns how `candidate` relates to `running`.
 */
update_cmp_t update_compare(const char *candidate, const char *running);

/** True if `running` is a clean release build, which may be replaced automatically. */
bool update_auto_allowed(const char *running);

typedef struct {
    char version[33];
    char app[65]; // file name of the app image in the release
    uint32_t size;
    uint8_t sha256[32];
} update_manifest_t;

/**
 * Parse a manifest.json (tools/release_assets.py) and pick the entry of `variant`. On error
 * `msg` says why (wrong project, no image for this variant, bad fields).
 */
esp_err_t update_parse_manifest(const char *json, size_t len, const char *variant,
                                update_manifest_t *out, char *msg, size_t msg_size);

/**
 * True for a release source (upd.repo): a GitHub repository "owner/name", or the URL of a
 * directory holding manifest.json and the images ("http(s)://host/path/", self-hosted or local
 * tests; plain HTTP is protected only by the SHA-256 from the manifest).
 */
bool update_repo_valid(const char *repo);

/** URL of the newest release's manifest of `repo`. */
esp_err_t update_manifest_url(const char *repo, char *out, size_t size);

/** URL of the app image of `m` (pinned to its release, not "latest"). */
esp_err_t update_app_url(const char *repo, const update_manifest_t *m, char *out, size_t size);

/**
 * Append a throw-away query ("?t=<nonce>") to a github.com URL without one; other URLs stay as
 * they are. github.com answers release downloads with a redirect to a link that is valid for
 * 5 minutes, and serves that redirect from a cache; other projects report expired links ("618
 * jwt:expired"). A URL that was never asked for gets a new link.
 */
esp_err_t update_fresh_url(char *url, size_t size, uint32_t nonce);

/**
 * Append the query of the Location header `location` to the redirect target `url`, which
 * esp_http_client_get_url() returns without it. The query of GitHub's download links is their
 * signature. ESP_ERR_INVALID_SIZE: does not fit, `url` is unchanged.
 */
esp_err_t update_add_query(char *url, size_t size, const char *location);

typedef enum {
    UPDATE_MODE_MANUAL = 0, // upd.mode: only when asked
    UPDATE_MODE_NOTIFY = 1, // check daily, show it in the web UI
    UPDATE_MODE_AUTO = 2,   // check daily, install at night
} update_mode_t;

typedef enum { UPDATE_DO_NOTHING, UPDATE_DO_CHECK, UPDATE_DO_INSTALL } update_action_t;

/**
 * What the periodic timer should do. `uptime_s`: seconds since start; `last_check_s`: uptime of
 * the last check, -1 if none; `local_hour`: 0..23, -1 if the time is not known; `available`: the
 * last check found a newer release; `auto_ok`: update_auto_allowed() of the running firmware.
 */
update_action_t update_plan(update_mode_t mode, int64_t uptime_s, int64_t last_check_s,
                            int local_hour, bool available, bool auto_ok);

// --- chips -----------------------------------------------------------------------------------

/** Start the periodic check (upd.mode). `automatic` false (safe mode): only on request. */
void update_init(bool automatic);

/** Check for a new release in the background. ESP_ERR_INVALID_STATE if a job runs. */
esp_err_t update_check(void);

/**
 * Check and install the newest release in the background, then restart. Also installs over a
 * development build; never an older release. ESP_ERR_INVALID_STATE if a job runs.
 */
esp_err_t update_install(void);

typedef struct {
    const char *state;    // "idle", "checking", "downloading", "restarting"
    char running[33];     // running version
    char latest[33];      // version of the newest release, "" before the first check
    bool installing;      // the running job installs (not only a check)
    bool available;       // the newest release can be installed
    bool auto_ok;         // the running firmware may be replaced automatically
    int64_t checked;      // Unix time of the last successful check, 0 if none
    uint32_t done, total; // download progress in bytes
    char error[96];       // last error, "" if none
    char repo[64];        // release source (upd.repo)
} update_status_t;

void update_get_status(update_status_t *out);

/** `cb` is called (from the update task) when state, error or progress (10 % steps) change. */
void update_on_change(void (*cb)(void));

#ifdef __cplusplus
}
#endif
