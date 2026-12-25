#include "app_log.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "peos/peos.h"
#include "peos/thread.h"

#define RING (64u * 1024u)   // a power of 2: half a second of the slowest log

static char g_ring[RING];
static uint32_t g_head, g_tail;   // written by the desktop, sent by the thread
static uint32_t g_skipped;        // lines, not told yet
static uint8_t g_started;
static uint8_t g_stack[32 * 1024] __attribute__((aligned(16)));

static void app_log_thread(void *arg) {
    (void)arg;
    static char out[1024];
    for (;;) {
        uint32_t head = __atomic_load_n(&g_head, __ATOMIC_ACQUIRE), tail = g_tail;
        if (head == tail) {
            uint32_t n = __atomic_exchange_n(&g_skipped, 0u, __ATOMIC_ACQ_REL);
            if (n) {
                int l = snprintf(out, sizeof(out), "[STARLIGHT] %u lines of the apps not in the log: too many at once\n",
                                 (unsigned)n);
                (void)peos_write_fd(1, out, (size_t)l);
                continue;
            }
            (void)peos_wait_word(&g_head, head, PEOS_WAIT_FOREVER);
            continue;
        }
        // Whole lines where they fit, so that another program's text does not
        // come out in the middle of one.
        uint32_t n = 0, cut = 0;
        while (tail + n != head && n < sizeof(out)) {
            out[n] = g_ring[(tail + n) & (RING - 1u)];
            if (out[n++] == '\n') cut = n;
        }
        if (cut) n = cut;
        (void)peos_write_fd(1, out, n);
        __atomic_store_n(&g_tail, tail + n, __ATOMIC_RELEASE);
    }
}

static uint32_t put(uint32_t at, const char *s, size_t n) {
    for (size_t i = 0; i < n; i++) g_ring[(at + i) & (RING - 1u)] = s[i];
    return at + (uint32_t)n;
}

void sl_app_log(const char *title, const char *line, size_t len) {
    if (!g_started) {
        g_started = 1u;
        if (peos_thread_spawn(app_log_thread, NULL, g_stack + sizeof(g_stack)) <= 0) g_started = 2u;
    }
    if (g_started == 2u) {   // no thread: written here
        printf("[%s] %s\n", title, line);
        return;
    }
    size_t tn = strlen(title), need = tn + len + 4u;
    uint32_t head = g_head;
    if (need > RING - (head - __atomic_load_n(&g_tail, __ATOMIC_ACQUIRE))) {
        __atomic_fetch_add(&g_skipped, 1u, __ATOMIC_ACQ_REL);
        return;
    }
    uint32_t at = put(head, "[", 1);
    at = put(at, title, tn);
    at = put(at, "] ", 2);
    at = put(at, line, len);
    at = put(at, "\n", 1);
    __atomic_store_n(&g_head, at, __ATOMIC_RELEASE);
    (void)peos_wake(&g_head, 1);
}
