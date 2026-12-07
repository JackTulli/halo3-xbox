// Single source of truth for the current PC release version and its launch MOTD popup card.
// Shown once per version on interactive main-menu launch (set HALO3_SHOW_UPDATE_TOAST=1 to preview again,
// or 0 to suppress).
#pragma once

#define PORT_RELEASE_VERSION "v0.10.0"
#define PORT_RELEASE_MOTD_HEADER "HALO 3 UPDATED"
#define PORT_RELEASE_MOTD_SUBTITLE "TITLE UPDATE " PORT_RELEASE_VERSION

typedef struct {
    const char *heading;
    const char *detail;
} port_release_note_item;

static const port_release_note_item k_port_release_notes[] = {
    { "Major CPU & Vulkan Performance Overhaul",
      "Added an async Vulkan submit worker, compact typed command stream, descriptor/UBO fast paths, and engine hot-path caches for +50-75% higher peak firefight frame rates." },
    { "AMD & ABI 6 Shader Fixes",
      "Fixed wide vertex fetches producing black frames on AMD Windows Vulkan drivers (26.11.2) and repaired ABI 6 compute shader SPIR-V generation." },
    { "4K HD Assets & Live Lobby Banners",
      "Renamed HD Text to HD Assets with 4K HD map/mission lobby banners across all 34 maps and instant live banner reloads when toggled." },
    { "Integrated GPU & Netcode Fixes",
      "Relaxed Vulkan limits with automatic Performance Shader fallback for integrated GPUs, and fixed vehicle placement buffer sizing in networked matches." },
};
