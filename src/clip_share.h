#pragma once
// The clipboard's pictures, to and from the apps (docs/release-1.0.0-plan.md,
// phase 16; SLUI SDK 1.0.45). The pixels go in shared memory Starlight makes
// for that app alone; the clipboard keeps a copy of its own, so nobody
// changes a picture once it is copied.
//   an app copies:  HOST CLIPBOARD_IMAGE token w h name
//                   <- HOST CLIPBOARD_IMAGE token id len (id 0: refused)
//                   HOST CLIPBOARD_IMAGE_DONE token ok
//   an app pastes:  HOST CLIPBOARD_GET_ANY
//                   <- HOST CLIPBOARD_PICTURE id len w h name (a text comes
//                      as EVENT CLIPBOARD, as for CLIPBOARD_GET)
//                   HOST CLIPBOARD_PICTURE_DONE id
//   what it holds:  HOST CLIPBOARD_WATCH 0|1
//                   <- HOST CLIPBOARD_KIND 0|1|2 (nothing, text, a picture),
//                      at once and at every change
#include <stddef.h>
#include <stdint.h>

#include "starlight.h"

void sl_clip_share_begin(void *app, uint32_t token, uint32_t w, uint32_t h, const char *name);
void sl_clip_share_done(sl_ctx_t *ctx, void *app, uint32_t token, uint32_t ok);
void sl_clip_share_send(sl_ctx_t *ctx, void *app);   // the picture in use
void sl_clip_share_sent(void *app, uint32_t id);
void sl_clip_share_watch(void *app, int on);
void sl_clip_share_kind_changed(uint32_t kind);      // from clipboard.c
void sl_clip_share_app_gone(void *app);
