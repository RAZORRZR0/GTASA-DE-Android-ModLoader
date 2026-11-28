# qol

Quality-of-life tools for GTA SA DE Android 1.87.0. Settings: `QoL.ini`, edited on the pause menu's mods page
(ModMenu calls `GTAML_OnConfigChanged`); the ini is also re-read within about a second when edited by hand.
`SaveNow` and `TeleportToWaypoint` are taps: any change of their value runs the action once.

| Feature | How (libUE4.so 1.87.0) | Device-tested (Poco F6) |
|---|---|---|
| Save anywhere | `C_PcSave::SaveSlot(PcSaveHelper, slot, false)`, the plain write `SaveDataInSlot` ends with (that one also passes 6 h, ends gang wars, clears pickups and wanted level). Refused while `CTheScripts::IsPlayerOnAMission()`. Slots 1-6 (6/7 index are the game's special slots). | Saved to `GTASAsf6.sav` from the ini and from ModMenu; loaded back at the same spot. |
| Teleport to waypoint | Waypoint = `CRadar::ms_RadarTrace` entry with flags (+0x29) & 0x4002; position +0x08. `CStreaming::LoadSceneCollision`, `CWorld::FindGroundZForCoord`, then the `Teleport(CVector, bool)` virtual (slot found in the ped's vtable; vehicles checked against the known overrides). | Grove Street to Market, landed on the ground. |
| Keep weapons | Wraps `CGameLogic::HandleRespawnAtHospital` / `HandleRespawnAtPoliceStation`: `StorePedsWeapons` before, weapon models loaded, `RestorePedsWeapons` after, then `GiveWeapon` for anything it skipped (brass knuckles). `SavedWeaponSlots` is put back. | Death: all 10 weapons kept. Arrest: same code path, not run on device. |
| Auto-reload | Hook `CPed::SetCurrentWeapon(int)`: `CWeapon::Reload` on the weapon switched away from (player only). | Pistol clip 3 -> 17 on switch. |
| HUD toggle | Skips `CHud::Draw` and `CTouchInterface::DrawAll` (CLEO also hooks `CHud::Draw`, both via `aml->Hook`). Buttons still work; Back opens the pause menu. | HUD and buttons hidden, Back works. |
| Ped / traffic density | `CPopulation::PedDensityMultiplier`, `CCarCtrl::CarDensityMultiplier` scaled each frame at the start of `CGameLogic::Update`; game and script writes are the base. | 0.5 / 2.0 applied, base kept. |
| Skip legal screens | `UUI_LegalScreen::ShouldShow_Implementation` -> false (ratings + privacy; the R* logos are in the same sequence). The privacy policy is not marked accepted. | Main menu ~7 s after launch (stock: logos, black wait, legal). |

Messages use `CMessages::AddMessageJumpQ` (subtitle line): `CHud::SetHelpMessage` takes only text keys and shows
literal text as "<text> missing!".

Build: `ndk-build NDK_PROJECT_PATH=. APP_BUILD_SCRIPT=Android.mk APP_PLATFORM=android-23 APP_ABI=arm64-v8a APP_STL=c++_static`
(also in `mods/build.sh`). Morphe: "Add quality-of-life tools" (`ModPatches.kt`), copied by `sync-mods.sh`.
