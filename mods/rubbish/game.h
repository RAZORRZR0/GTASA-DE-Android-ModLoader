// Script-command layer for the Rubbish-DE port: each function runs the game's own SA script command
// handler (libUE4.so 1.87.0) through a private CRunningScript, so behaviour matches the PC script.
#pragma once
#include <string>
#include <vector>

struct Vec3 { float x, y, z; };

bool game_init(void *ue4);                 // false (and logged) if a needed symbol is missing
void game_tick(void (*fn)());              // fn runs once per frame inside CTheScripts::Process
void log_line(const char *fmt, ...);       // logcat tag "Rubbish-DE"
std::string ini_get(const char *section, const char *key); // configs/Rubbish-DE.ini, "" if missing
bool ini_has(const char *section, const char *key);
float rnd();                               // Math.random()

std::vector<int> pool_handles(bool vehicles); // live handles of the object / vehicle pool
bool riots_on();                           // gbLARiots (set by SET_LA_RIOTS)
bool on_mission();                         // ONMISSION

// Script commands (names and argument order as in CLEO Redux's native()).
bool DOES_OBJECT_EXIST(int obj);
bool DOES_VEHICLE_EXIST(int car);
bool HAS_MODEL_LOADED(int model);
bool IS_CHAR_IN_ANY_CAR(int ped);
bool IS_CHAR_ON_FOOT(int ped);
bool IS_LINE_OF_SIGHT_CLEAR(float x1, float y1, float z1, float x2, float y2, float z2, bool buildings, bool cars, bool chars, bool objects, bool particles);
bool IS_PLAYER_PLAYING(int player);
bool IS_POINT_ON_SCREEN(float x, float y, float z, float radius);
bool IS_THIS_MODEL_A_HELI(int model);
int CREATE_OBJECT_NO_OFFSET(int model, float x, float y, float z);
void DELETE_OBJECT(int obj);
void FREEZE_OBJECT_POSITION(int obj, bool state);
void MARK_OBJECT_AS_NO_LONGER_NEEDED(int obj);
void MARK_MODEL_AS_NO_LONGER_NEEDED(int model);
void REQUEST_MODEL(int model);
void SET_OBJECT_COLLISION(int obj, bool state);
void SET_OBJECT_COORDINATES(int obj, float x, float y, float z);
void SET_OBJECT_ROTATION(int obj, float x, float y, float z);
Vec3 GET_ACTIVE_CAMERA_COORDINATES();
int GET_AREA_VISIBLE();
Vec3 GET_CAR_COORDINATES(int car);
int GET_CAR_MODEL(int car);
float GET_CAR_SPEED(int car);
Vec3 GET_CAR_SPEED_VECTOR(int car);
Vec3 GET_CHAR_COORDINATES(int ped);
float GET_CHAR_SPEED(int ped);
Vec3 GET_CHAR_VELOCITY(int ped);
int GET_CITY_PLAYER_IS_IN(int player);
int GET_GAME_TIMER();
float GET_GROUND_Z_FOR_3D_COORD(float x, float y, float z);
void GET_MODEL_DIMENSIONS(int model, Vec3 &min, Vec3 &max);
std::string GET_NAME_OF_INFO_ZONE(float x, float y, float z);
int GET_OBJECT_MODEL(int obj);
Vec3 GET_OFFSET_FROM_CHAR_IN_WORLD_COORDS(int ped, float x, float y, float z);
int GET_PLAYER_CHAR(int player);
float GET_WATER_HEIGHT_AT_COORDS(float x, float y, bool waves);
int STORE_CAR_CHAR_IS_IN_NO_SAVE(int ped);
