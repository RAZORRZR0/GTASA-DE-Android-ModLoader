# modmenu

Adds a **mods** entry to the pause menu (and main menu), placed before *exit*. The goal is a native-looking screen where each mod can be turned on/off and its ini edited.

## Status
Working on device (main + pause menu, Poco F6): mod list with on/off, per-mod settings page (Bool/Choice/number keys
editable, live when the mod exports `GTAML_OnConfigChanged`), the screen and tags below. Design and internals: `docs/mods_menu_design.md`; Blueprint RE: `docs/bp_decompiled.md`.

## Screen
- **mods tab:** every installed mod. Tap a mod to open its page; its arrows turn it on or off ("(restart)" until the
  next launch, when the file state differs from what is loaded).
- **Sub-tabs:** shortcuts to the 4 mods with the most settings (the copied Options tab has 5 tab buttons).
- **A mod's page:** "< All mods", Load at Game Start, then the ini by section. Section headers (accent text; a bar while
  open) collapse and expand. Tapping a setting's name shows its explanation (the comment above it) under it; the
  arrows change it. Changes rebuild the page in place, keeping the scroll position. At the end: "Advanced settings"
  (when a section is tagged so) and "Reset to defaults" (two taps; skips `@action` keys).
- **Defaults** come from the patched APK's `assets/gtade/configs/<ini>`, else `configs/defaults/<ini>` (manual installs).

## Ini tags for mod authors
Comment lines `; @tag value` in the block above a key or a `[Section]` line. They are not shown as explanation text.

| Tag | On | Effect |
|---|---|---|
| `@label Text` | key, section | Name shown instead of the key/section name split into words |
| `@unit u` | number key | Shown after the value (`%` and `x` attach: `50%`, `1.5x`; others after a space: `30 s`); slider labels get `(u)` |
| `@action Verb` | 0/1 key | A button showing Verb (no arrows). A tap flips 0/1 and saves, so the mod acts on any change |
| `@collapsed` | section | Starts collapsed |
| `@advanced` | section | Hidden until "Advanced settings" is on |

Existing comment conventions still apply: `; N = text` lines make a choice list, `; range: A..B` a slider.

## Build / test
```
~/Library/Android/sdk/ndk/27.3.13750724/ndk-build NDK_PROJECT_PATH=. APP_BUILD_SCRIPT=Android.mk APP_PLATFORM=android-23 APP_ABI=arm64-v8a APP_STL=c++_static
c++ -std=c++17 -Wall -o /tmp/test_core test_core.cpp modmenu_core.cpp && /tmp/test_core
```
Deploy `libs/arm64-v8a/libmodmenu.so` to `mods/` and `configs/modmenu.ini` to `configs/`. Then run `adb logcat -s ModMenu`.

Expected log: `installed`, then `names resolved`, then on opening the pause menu `GTASA_PauseMenu_Mobile: inserted 'mods' at 7 (tab class copied from index 5)`.
