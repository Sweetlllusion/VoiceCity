// The game's natives, by their 64-bit ids. Names, arguments and meanings follow the rage.tools NativeDB, where
// most speech and memory natives are named by guess: what the log shows is how they really behave.
#pragma once

#include <cstdint>

namespace N {
constexpr uint64_t PLAYER_PED_ID = 0x6471F11FF69D8A77ull;
constexpr uint64_t GET_PLAYER_INDEX = 0x26A8372BB81C7A4Full;
constexpr uint64_t GET_PLAYER_INTERACTION_TARGET_ENTITY = 0x3CD0DB1EC11E0857ull;  // (player, out, bool, bool) -> bool
constexpr uint64_t DOES_ENTITY_EXIST = 0xD1F0E9882BD42914ull;
constexpr uint64_t IS_ENTITY_A_PED = 0xD225B15A307E896Eull;
constexpr uint64_t GET_ENTITY_MODEL = 0x6DEF2C9A2589560Cull;  // 64-bit model key
constexpr uint64_t GET_PLAYING_SPEECH_CONTEXT = 0x56C92433B5671DD7ull;
constexpr uint64_t GET_LAST_PLAYED_SPEECH_FOR_PED = 0x897996699400483Dull;
constexpr uint64_t IS_ANY_SPEECH_PLAYING = 0xA05C61368D6F8DCAull;
constexpr uint64_t IS_PED_IN_ANY_CONVERSATION = 0xEE263907AB4E780Eull;  // (ped, bool) -> bool
constexpr uint64_t DOES_CONTEXT_EXIST_FOR_THIS_PED = 0x686575CC36EAAA0Cull;  // (ped, context, bool) -> bool
constexpr uint64_t GET_PED_PERSONALITY = 0xD7A983AE08CAD2D6ull;
constexpr uint64_t GET_PED_HAS_INTERACTED_WITH_PLAYER = 0xBB4954CB6B81BC0Aull;   // (ped, 0, type, ms) -> bool
constexpr uint64_t PLAY_PED_AMBIENT_SPEECH_NATIVE = 0xD72BDB9D71FB0122ull;        // (ped, params*) -> bool
// Interactions: (kind, pos, entity, vector, bool, bool, int, bool) -> id, as the ambient script calls it.
constexpr uint64_t SET_PLAYER_ACTION_PROMPT_LABEL = 0x6377BDA09140EF83ull;     // (id, text label)
constexpr uint64_t ADD_INTERACTION_OPTION_FLAG = 0x48226A6B6C29437Cull;        // (id, flag)
constexpr uint64_t GRANT_INTERACTION = 0x1E2183CFA8476A5Bull;
constexpr uint64_t IS_INTERACTION_READY = 0x127634E91716C1A1ull;  // (id, bool) -> bool
constexpr uint64_t IS_INTERACTION_INACTIVE = 0x3960C73EA0A64600ull;
constexpr uint64_t IS_INTERACTION_DISABLED = 0x8BA5CC8DCA89ED52ull;
constexpr uint64_t HAS_INTERACTION_TASK_STARTED = 0x28C9D763666638E0ull;
constexpr uint64_t GET_HAS_INTERACTION_BEEN_COMPLETED = 0xBBCAC00C33D6CC3Cull;
constexpr uint64_t GET_LOCAL_PLAYER_INPUT_FOR_INTERACTION = 0x53D9A003883D029Eull;      // (id) -> int
constexpr uint64_t GET_LOCAL_PLAYER_HOLD_INTERACTION_PROGRESS = 0x78981250A8645F75ull;  // (id) -> float
constexpr uint64_t GET_LOCAL_PLAYER_INTERACTION_ACTIVE = 0xDFE5F354C7FB0E05ull;         // (kind) -> bool
// (pos, radius, 4 bools, out, 4 bools... as read by the handler: pos, radius, b, b, out*, b, b, b, b) -> bool.
// Writes a 16-byte entity, or zeros. The bools only widen which peds count; all true, and Voice City filters.
constexpr uint64_t GET_CLOSEST_PED = 0x58807E9B3CC54789ull;
constexpr uint64_t GET_ENTITY_COORDS = 0x6C660BB25792A0F9ull;          // (entity, bool) -> Vector3
constexpr uint64_t GET_ENTITY_FORWARD_VECTOR = 0xA44F6468DBED263Full;  // (entity) -> Vector3
constexpr uint64_t IS_PED_ON_FOOT = 0x4C80A64DFE011982ull;
constexpr uint64_t IS_PED_HUMAN = 0x566D8862467FF9E2ull;
constexpr uint64_t IS_PED_DEAD_OR_DYING = 0x7736AFC7CCE82124ull;  // (ped, bool) -> bool
// The moment, for scene.cpp: the clock (verified-high), the ped's relationship group (its own word for cop, gang
// member, civilian), what it holds, and whether it is in a car or indoors.
constexpr uint64_t GET_CLOCK_HOURS = 0x3D4E6E6637D30DF7ull;                // () -> int
constexpr uint64_t GET_CLOCK_MINUTES = 0x47DC2440B1E9DDCEull;              // () -> int
constexpr uint64_t GET_PED_RELATIONSHIP_GROUP_HASH = 0x9D26A0FB82422FB7ull;  // (ped) -> hash
constexpr uint64_t IS_PED_ARMED = 0xF5C1568E3496F097ull;                   // (ped, int) -> bool
constexpr uint64_t GET_CURRENT_PED_WEAPON = 0x465FE2ABC5781BB4ull;         // (ped, out*, int, bool) -> bool
constexpr uint64_t IS_PED_IN_ANY_VEHICLE = 0xE2DA35F466854298ull;          // (ped, bool, bool, bool) -> bool
constexpr uint64_t GET_INTERIOR_FROM_ENTITY = 0xA89B909E4BE89767ull;       // (entity) -> int (0: outside)
constexpr uint64_t GET_INTERIOR_LOCATION_AND_NAMEHASH = 0xC3D4FD797BAE1782ull;  // (interior, int64* loc, int64* name)
// Where it is, for the `where` probe in remote.cpp (corroborated in the NativeDB; layouts are what the probe is for).
constexpr uint64_t GET_STREET_NAME_AT_COORD = 0x4B3E1B3FD14BEF8Dull;  // (Vector3, Hash* street, Hash* crossing)
constexpr uint64_t GET_ROOM_KEY_FROM_ENTITY = 0x14AD5039F891B91Full;  // (entity) -> hash
constexpr uint64_t GET_INTERIOR_AT_COORDS = 0xA3B96F8F322C9361ull;    // (Vector3) -> interior
constexpr uint64_t FIND_SCRIPT_AREA_AT_COORDS = 0xD502D51366AA74F3ull;  // (Vector3) -> hash (low confidence)
// For the unattended place sweep (`tp`, `unfreeze` in remote.cpp): put the player somewhere and hold it there while the area
// streams in.
constexpr uint64_t SET_ENTITY_COORDS_NO_OFFSET = 0x53E25C7ADC65CCAEull;  // (entity, Vector3, bool, bool, bool, float)
constexpr uint64_t FREEZE_ENTITY_POSITION = 0x294E68AB82610485ull;       // (entity, bool)
constexpr uint64_t REQUEST_COLLISION_AT_COORD = 0x9D5FCC36F5C8DF0Eull;   // (Vector3)
constexpr uint64_t SET_ENTITY_INVINCIBLE = 0x3BD903475A3C78C9ull;        // (entity, bool)
// Not used: 0xAB0564C417F0A05F, which the native tables call GET_AMBIENT_VOICE_NAME_HASH (a guess from GTA V's names),
// is no voice getter in this build. Its handler (build 1.0.2.1, RVA 0x4BF3B80) makes a new engine object that refers to
// the ped (from a pool, with the ped's pool handle in it) and returns that object's address: another number at every
// call, the low half of a heap address (63fa7838, 847c7b20...), never the same for the same ped. The game has no getter
// for a ped's voice at all; voices::identify() finds it from its repertoire and voices::speaker() keys it.
// The lock-on menu, as the missions build it (scripts disassembled with SixNG's script-code).
constexpr uint64_t DISABLE_PED_AMBIENT_INTERACTIONS = 0x4B82B05DFBDE3A99ull;  // (ped, 1 before / 0 on release)
constexpr uint64_t REGISTER_INTERACTION_GROUP = 0x4C941FA2C85614FEull;  // (def, pos, entity, vec, b, b, int, b, b) -> id
constexpr uint64_t UNREGISTER_INTERACTION_GROUP = 0xD00BBC05BA38C563ull;
constexpr uint64_t IS_INTERACTION_GROUP_VALID = 0x930F936E10AE013Eull;
constexpr uint64_t GET_PLAYER_GROUP_OPTION_BY_NAME = 0xE6BEECFBD2FD1986ull;  // (group, slot name) -> option id
constexpr uint64_t ADD_INTERACTION_GROUP_FLAG = 0xCD4EDA6803090AFBull;       // (group, flag)
// What marks an NPC as scripted (a mission's, a shop's), and how loud a ped's voice is.
constexpr uint64_t IS_ENTITY_A_MISSION_ENTITY = 0xB24B442EEC7E6F09ull;  // (entity) -> bool
constexpr uint64_t GET_ENTITY_SCRIPT = 0x5B4D4934A2E49B9Eull;           // (entity) -> script name hash, 0 when none
constexpr uint64_t GET_PED_INTERACTION_PERSONALITY = 0x4507736D2852C381ull;  // (ped) -> hash
constexpr uint64_t SET_PED_VOICE_VOLUME = 0xDBD39D942FA529E0ull;        // (ped, float): "guide" confidence
constexpr uint64_t IS_PED_MALE = 0x8B7745B99260A055ull;
constexpr uint64_t SET_AMBIENT_VOICE_NAME = 0x86D46EAE7127A875ull;  // (ped, voice hash): the key of the voice index
// v9: what an NPC does with you (tasks), what it is doing (live context) and what it hears. Hashes from the ViceHook SDK's
// natives.h (arguments as it lists them: those marked "?" are not checked in the game, `act` in remote.cpp tries them).
constexpr uint64_t CLEAR_PED_TASKS = 0xE9500D321E10C3EDull;                // (ped, bool, bool)
constexpr uint64_t TASK_TURN_PED_TO_FACE_ENTITY = 0xEEACAC53A52DC2BFull;   // (ped, target, ms, float, float, float)
constexpr uint64_t TASK_STAND_STILL = 0x126CE6A66E641EC1ull;               // (ped, ms)
constexpr uint64_t TASK_WALK_AWAY = 0xE197A706FB530538ull;                 // (ped, from)
constexpr uint64_t TASK_FLEE_PED = 0x9202831602BAE8A5ull;                  // (ped, from, int, int) ?
constexpr uint64_t TASK_COMBAT_PED = 0xF8453B7B0E991B7Bull;                // (ped, target, hash, int, int, int) ?
constexpr uint64_t TASK_HANDS_UP = 0x865806EF0D154CE6ull;                  // (ped, ms, target, int, int) ?
constexpr uint64_t TASK_FOLLOW_TO_OFFSET_OF_ENTITY = 0xCA847381CFB51BD1ull;  // (ped, target, Vector3, speed, ms, stop, b x5) ?
constexpr uint64_t TASK_WANDER_STANDARD = 0xD8B095E444631F88ull;           // (ped, float, int)
constexpr uint64_t TASK_USE_NEAREST_SCENARIO_TO_COORD = 0x9991D4F1CDD40215ull;  // (ped, Vector3, radius, ms, b, b, b, b)
constexpr uint64_t TASK_START_SCENARIO_IN_PLACE_HASH = 0xEDD6EAB0ADB4ABC9ull;  // (ped, scenario hash, ms, play enter anim, hash, float, bool): ViceNET's call, run in game
constexpr uint64_t IS_SPHERE_VISIBLE = 0x05D67639D16BE4A0ull;               // (Vector3, radius): in the camera's view
constexpr uint64_t SET_PED_AS_NO_LONGER_NEEDED = 0xC9AB631CDA6A22BDull;     // (ped*): by pointer to the handle, as ViceNET calls it
constexpr uint64_t SET_PED_KEEP_TASK = 0xF043FD1068E2C789ull;              // (ped, bool)
constexpr uint64_t STOP_PED_SPEAKING = 0xAADF1C2C629B28BFull;  // (ped, bool): no speech of its own while true
constexpr uint64_t SET_BLOCKING_OF_NON_TEMPORARY_EVENTS = 0x9268240B607556B2ull;  // (ped, bool): no reaction of its own
constexpr uint64_t STOP_CURRENT_PLAYING_AMBIENT_SPEECH = 0x90F124F047413F35ull;  // (ped, int)
constexpr uint64_t IS_PED_USING_ANY_SCENARIO = 0x7F07AEBCA854B5CFull;      // (ped, bool)
constexpr uint64_t GET_SCENARIO_TYPE_PED_IS_USING = 0xAA78625DD2FA8E44ull;  // (ped) -> scenario hash (joaat of its name)
constexpr uint64_t IS_PED_RUNNING_MOBILE_PHONE_TASK = 0x7D0DA88AD501AD08ull;  // (ped, bool)
constexpr uint64_t IS_PED_RUNNING = 0xE890D75D3AD79003ull;
constexpr uint64_t IS_PED_WALKING = 0xD464F8E521B3E7B4ull;
constexpr uint64_t IS_PED_SPRINTING = 0xD3F03E97A81BA832ull;
constexpr uint64_t IS_PED_STILL = 0x1070FE7F53D6DAC1ull;
constexpr uint64_t IS_PED_IN_COMBAT = 0x9959D871B7A60E03ull;               // (ped, target or none)
constexpr uint64_t IS_PED_FLEEING = 0xC7E07B7D44331FF4ull;
constexpr uint64_t IS_PED_RAGDOLL = 0xA7E3A4AAB81B1688ull;
constexpr uint64_t IS_PED_SWIMMING = 0xED6A4B3D621CD89Cull;
constexpr uint64_t IS_PED_DUCKING = 0x4A3A181499F79EF6ull;
constexpr uint64_t IS_PED_SHOOTING = 0x32F80E5ECB9E97D7ull;
constexpr uint64_t IS_PED_DRUNK = 0x10E774DDAF0EDB19ull;                   // _IS_PED_DRUNK
constexpr uint64_t IS_PED_FACING_PED = 0xF5ABA55C28E9B624ull;              // (ped, other, angle)
constexpr uint64_t IS_PLAYER_FREE_AIMING_AT_ENTITY = 0x978EC2DA73983EE3ull;  // (player index, entity)
constexpr uint64_t GET_PLAYER_WANTED_LEVEL = 0xF6740262543ACD06ull;        // (player index) ?
constexpr uint64_t GET_ENTITY_SPEED = 0x5ACC207E04945AEFull;
constexpr uint64_t GET_ENTITY_HEADING = 0x91D0AAF83DCF226Aull;
constexpr uint64_t GET_FINAL_RENDERED_CAM_COORD = 0x13D4BE90ACAD1FDAull;
constexpr uint64_t GET_FINAL_RENDERED_CAM_ROT = 0x7A22D9359FD97A42ull;     // (order 2) -> Vector3 degrees
constexpr uint64_t GET_PED_NEARBY_PEDS = 0x8173B594DC070A03ull;            // (ped, out*, -1): out[0] -> the game's array (readNearby)
constexpr uint64_t GET_PED_NEARBY_VEHICLES = 0x05DEF27D30079634ull;        // (ped, out*)
constexpr uint64_t GET_PREV_WEATHER_TYPE_HASH_NAME = 0x4358CD16B414BD51ull;
constexpr uint64_t GET_NEXT_WEATHER_TYPE_HASH_NAME = 0x09D5557CAEFDE2C9ull;
constexpr uint64_t IS_ENTITY_A_VEHICLE = 0xA03313B33C26950Bull;            // (entity)
// v12, extra context (extra_context=1). Hashes and arguments are the ViceHook SDK's (sdk/inc/natives.h); not run in the game yet.
constexpr uint64_t GET_CLOCK_DAY_OF_WEEK = 0x804CFF89B22FD2B3ull;          // () -> int (0 = Sunday)
constexpr uint64_t GET_CLOCK_MONTH = 0x86154E53D2BB1703ull;                // () -> int (0 = January)
constexpr uint64_t GET_ENTITY_HEALTH = 0x158C3F087DC97878ull;              // (entity) -> int
constexpr uint64_t GET_PED_MAX_HEALTH = 0x17CDB10CB8FF5BE9ull;             // (ped) -> int
constexpr uint64_t IS_PED_IN_MELEE_COMBAT = 0xE152AEA6B1DF64D3ull;         // (ped) -> bool
constexpr uint64_t IS_EXPLOSION_IN_SPHERE = 0x27D3446F29D227B9ull;         // (type, Vector3, radius) -> bool (type -1: any)
// `facts` probe (remote.cpp): candidates for more facts, from the ViceHook SDK, not yet run in the game. Hashes and arguments are the SDK's.
constexpr uint64_t GET_PED_MONEY = 0x45784518C096EBA4ull;  // (Entity p0)
constexpr uint64_t GET_ENTITY_POPULATION_TYPE = 0x492847A4521D779Dull;  // (Entity p0)
constexpr uint64_t IS_PED_IN_GROUP = 0x2B53008BA76E353Aull;  // (Entity p0, BOOL p1)
constexpr uint64_t IS_PED_CARRYING_SOMETHING = 0x77EB5C9408E69D2Full;  // (Entity p0, Hash p1)
constexpr uint64_t IS_ENTITY_ON_SCREEN = 0x272487E09EC3EA2Aull;  // (Entity p0)
constexpr uint64_t IS_ENTITY_IN_WATER = 0x53BB98DC221A3EDAull;  // (Entity p0)
constexpr uint64_t GET_ENTITY_TYPE = 0x5B994B1F68096953ull;  // (Entity p0)
constexpr uint64_t GET_ENTITY_ALPHA = 0xB050D415E44AFE9Dull;  // (Entity p0)
constexpr uint64_t GET_PED_RELATIONSHIP_GROUP_DEFAULT_HASH = 0xE84E1C71BD022F0Full;  // (Entity p0)
constexpr uint64_t IS_PED_IN_WRITHE = 0xD91829BF21492ADEull;  // (Entity p0)
constexpr uint64_t IS_PED_BEING_ARRESTED = 0xBA0129776F5F60C5ull;  // (Entity p0)
constexpr uint64_t VI_GET_PED_VITAL = 0x8A0D044446E8FB87ull;  // (Entity p0, int p1)
constexpr uint64_t VI_GET_PED_VITAL_MAX = 0x9B2B5774602469A3ull;  // (Entity p0, int p1)
constexpr uint64_t VI_IS_PED_USABLE = 0x2E7315027B8AAD03ull;  // (Entity p0, int p1)
constexpr uint64_t VI_GET_PERSCHAR_CHARACTER_HASH = 0xE14D40F7F7B2B95Dull;  // (Entity p0)
constexpr uint64_t GET_RAIN_LEVEL = 0x3ECFDDB46CE4A0B3ull;  // ()
constexpr uint64_t GET_SNOW_LEVEL = 0xBE41E8F6E1A28D8Full;  // ()
constexpr uint64_t GET_WIND_SPEED = 0xFBEEAF5B004818B1ull;  // ()
constexpr uint64_t GET_CLOCK_DAY_OF_MONTH = 0x3ABB7F5A20D02869ull;  // ()
constexpr uint64_t GET_CLOCK_YEAR = 0x73B5B7451EC9235Dull;  // ()
constexpr uint64_t VI_GET_PLAYER_CHARACTER_HASH = 0x6BB683FC651CCE47ull;  // (int p0)
constexpr uint64_t VI_GET_PLAYERS_LAST_VEHICLE_B = 0x4696A1E656B0C1F5ull;  // ()
constexpr uint64_t GET_ENTITY_HEIGHT_ABOVE_GROUND = 0x5F709C16F2C4A451ull;  // (Entity p0, BOOL p1)
constexpr uint64_t GET_PED_CONFIG_FLAG = 0x376D4AEC811ACEE7ull;  // (Entity p0, int p1)
}  // namespace N
