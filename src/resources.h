#pragma once

#define SL_RESOURCE_ROOT "/starlight"
#define SL_RESOURCE_CONFIG_DIR SL_RESOURCE_ROOT "/config"
#define SL_RESOURCE_CONFIG_FILE SL_RESOURCE_CONFIG_DIR "/settings.cfg"
#define SL_RESOURCE_THEME_FILE SL_RESOURCE_CONFIG_DIR "/theme.cfg"
#define SL_RESOURCE_DOCK_FILE SL_RESOURCE_CONFIG_DIR "/dock.cfg"
// Consigli's topics already seen; written with the notification of the first start.
#define SL_RESOURCE_TIPS_FILE SL_RESOURCE_CONFIG_DIR "/consigli.cfg"
// The first start of an installed PeOS (the Installer leaves the file):
// Starlight opens the Welcome app once; the app deletes the file.
#define SL_FIRSTBOOT_FILE "/system/config/firstboot"
#define SL_WELCOME_APP "/system/apps/welcome.app"
// Where each app's window was and how big (Soft UI plan, phase 12).
#define SL_RESOURCE_WINDOWS_FILE SL_RESOURCE_CONFIG_DIR "/windows.cfg"
#define SL_RESOURCE_FONT_DIR SL_RESOURCE_ROOT "/fonts"
#define SL_RESOURCE_FONT_DEFAULT SL_RESOURCE_FONT_DIR "/default.font"
#define SL_RESOURCE_KEYMAP_DIR SL_RESOURCE_ROOT "/keymaps"
#define SL_OS_CONFIG_DIR "/system/config"
#define SL_OS_DISPLAY_CONFIG_FILE SL_OS_CONFIG_DIR "/display.cfg"

#define SL_RESOURCE_CURSOR SL_RESOURCE_ROOT "/cursor.png"
#define SL_RESOURCE_BACKGROUND SL_RESOURCE_ROOT "/backgrounds/starlight.png"
#define SL_RESOURCE_CURSOR_ALT SL_RESOURCE_ROOT "/cursor_2.png"
#define SL_RESOURCE_BACKGROUND_ALT SL_RESOURCE_ROOT "/backgrounds/perla.png"   // the day theme's own
#define SL_RESOURCE_START_WAV SL_RESOURCE_ROOT "/start.wav"
#define SL_RESOURCE_COPYEFF_WAV SL_RESOURCE_ROOT "/copyeff.wav"
#define SL_RESOURCE_APP_PLACEHOLDER SL_RESOURCE_ROOT "/app_placeholder.png"
#define SL_RESOURCE_SKIN SL_RESOURCE_ROOT "/skin/skin.slsk"
// The app icons' SVGs: Artemis draws its sizes (56, 112) from them, not the skin.
#define SL_RESOURCE_ICON_DIR SL_RESOURCE_ROOT "/skin/icons"
