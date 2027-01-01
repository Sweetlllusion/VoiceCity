cmake_minimum_required(VERSION 3.21)
project(VoiceCity VERSION 0.1.0 LANGUAGES CXX)  # the version the log prints; CHANGELOG.md says what is in it

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded")  # no VC++ runtime DLL needed beside the game

# ViceHook's SDK: its headers (inc) and ViceHook.lib. Either the SDK folder of a ViceHook release zip, or a built ViceHook checkout:
#   cmake -S plugin -B plugin/build -G "Visual Studio 17 2022" -A x64 -DVICEHOOK_DIR=C:/path/to/the/SDK-folder-or-checkout
# (or set the VICEHOOK_DIR environment variable). docs/building.md has the details.
set(VICEHOOK_DIR "$ENV{VICEHOOK_DIR}" CACHE PATH "ViceHook SDK folder (release zip) or built ViceHook checkout")
set(HAVE_VICEHOOK OFF)
if(NOT VICEHOOK_DIR)
    message(WARNING "VICEHOOK_DIR is not set: only the offline test (llmtest) is built, not the plugin. Point it at the SDK folder of a "
                    "ViceHook release (it holds inc/ and ViceHook.lib) or at a built ViceHook checkout: cmake ... -DVICEHOOK_DIR=<path>. "
                    "See docs/building.md.")
else()
    find_path(VICEHOOK_INCLUDE NAMES main.h natives.h
              HINTS "${VICEHOOK_DIR}" PATH_SUFFIXES inc sdk/inc SDK/inc SDK/sdk/inc NO_DEFAULT_PATH)
    find_library(VICEHOOK_LIB NAMES ViceHook
              HINTS "${VICEHOOK_DIR}" PATH_SUFFIXES . lib SDK SDK/lib build/Release Release NO_DEFAULT_PATH)
    if(NOT VICEHOOK_INCLUDE OR NOT VICEHOOK_LIB)
        message(FATAL_ERROR "Did not find ViceHook's SDK under ${VICEHOOK_DIR}: need inc/main.h (found: '${VICEHOOK_INCLUDE}') and "
                            "ViceHook.lib (found: '${VICEHOOK_LIB}'). See docs/building.md.")
    endif()
    message(STATUS "ViceHook SDK: ${VICEHOOK_INCLUDE}, ${VICEHOOK_LIB}")
    set(HAVE_VICEHOOK ON)
endif()

set(SW_DEFS WIN32_LEAN_AND_MEAN NOMINMAX _CRT_SECURE_NO_WARNINGS VOICECITY_VERSION="${PROJECT_VERSION}")

# The game side is split by what owns the state: the watched NPCs, their lines, the LT menu, the scripted
# dialogue, what the model knows, its requests, a turn, the overlay, and the trace.
if(HAVE_VICEHOOK)
    add_library(VoiceCity SHARED
        voicecity.cpp
        actor.cpp
        ambient.cpp
        ambientfile.cpp
        approach.cpp
        audio.cpp
        chronicle.cpp
        characters.cpp
        choices.cpp
        config.cpp
        context.cpp
        convlog.cpp
        director.cpp
        gamelines.cpp
        initiative.cpp
        instance.cpp
        json.cpp
        llm.cpp
        live.cpp
        log.cpp
        ltmenu.cpp
        migrate.cpp
        mind.cpp
        model.cpp
        npc.cpp
        pedvoice.cpp
        prompts.cpp
        provider.cpp
        reflect.cpp
        remote.cpp
        respawn.cpp
        roster.cpp
        scene.cpp
        speech.cpp
        subtitle.cpp
        targets.cpp
        trace.cpp
        turn.cpp
        voices.cpp
        vox.cpp speechapi.cpp)
    set_target_properties(VoiceCity PROPERTIES SUFFIX ".asi")
    target_include_directories(VoiceCity PRIVATE "${VICEHOOK_INCLUDE}")
    target_link_libraries(VoiceCity PRIVATE "${VICEHOOK_LIB}" winhttp ole32 psapi)
    target_compile_definitions(VoiceCity PRIVATE ${SW_DEFS})
    target_compile_options(VoiceCity PRIVATE /W4 /utf-8)
endif()

# Offline checks of the language-model link, the provider and the director (no game needed). ws2_32 is the test
# server's, in llmtest.cpp; WinHTTP is the client's, in llm.cpp.
add_executable(llmtest llmtest.cpp json.cpp llm.cpp director.cpp provider.cpp speechapi.cpp chronicle.cpp convlog.cpp roster.cpp
    prompts.cpp context.cpp initiative.cpp reflect.cpp log.cpp migrate.cpp instance.cpp ambientfile.cpp)
target_link_libraries(llmtest PRIVATE ws2_32 winhttp psapi)
target_compile_definitions(llmtest PRIVATE ${SW_DEFS})
target_compile_options(llmtest PRIVATE /W4 /utf-8)
