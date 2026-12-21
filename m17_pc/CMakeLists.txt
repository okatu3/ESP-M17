# m17_pc: a software-only M17 station for M17 reflectors, see README.md. Codec 2 (LGPL-2.1, built separately as a
# static library) does the voice; nothing else of this repository is used. Build with m17_pc\build.bat.
cmake_minimum_required(VERSION 3.16)
project(m17_pc C RC)

set(CODEC2_DIR "$ENV{USERPROFILE}/tools/codec2" CACHE PATH "Codec 2 source tree (built in build_w64)")
set(CODEC2_BUILD "${CODEC2_DIR}/build_w64" CACHE PATH "Codec 2 build tree with src/libcodec2.a")
if(NOT EXISTS "${CODEC2_BUILD}/src/libcodec2.a")
    message(FATAL_ERROR "libcodec2.a not found in ${CODEC2_BUILD}/src: build Codec 2 first (see README.md)")
endif()
add_library(codec2 STATIC IMPORTED)
set_target_properties(codec2 PROPERTIES IMPORTED_LOCATION "${CODEC2_BUILD}/src/libcodec2.a"
                      INTERFACE_INCLUDE_DIRECTORIES "${CODEC2_DIR}/src;${CODEC2_BUILD}")

# radio mode: the M17 over-the-air layer and 4FSK modem of m17_modem/core (also used by the ESP32-A1S modem)
set(RF_CORE "${CMAKE_CURRENT_LIST_DIR}/../m17_modem/core")
add_library(m17_core STATIC m17.c m17_engine.c m17_parrot.c license_check.c audio_win.c mic_win.c wav.c radio_win.c fm_path.c fm_eq.c
            "${RF_CORE}/m17_rf.c" "${RF_CORE}/m17_modem.c")
target_include_directories(m17_core PUBLIC "${CMAKE_CURRENT_LIST_DIR}" "${RF_CORE}")
target_compile_definitions(m17_core PRIVATE _USE_MATH_DEFINES _CRT_SECURE_NO_WARNINGS)
target_link_libraries(m17_core PUBLIC codec2 ws2_32 winmm)
target_sources(m17_core PRIVATE neural_rx.c)

# Neural receive voice (optional): M17-Project/Codec2-mod-neural (FARGAN) with M17-Project/Codec2-mod next to it.
# Both are LGPL-2.1; FARGAN's runtime from Opus is BSD-3-Clause. Codec2-mod has the same function names as Codec 2
# (codec2_decode, kiss_fft, ...), so its objects and FARGAN's are linked into one object with only c2f_* left global.
# Without them m17_pc builds as before and plays the classic Codec 2 voice.
set(C2NEURAL_DIR "$ENV{USERPROFILE}/tools/Codec2-mod-neural" CACHE PATH "Codec2-mod-neural source tree (optional)")
set(C2MOD_DIR "${C2NEURAL_DIR}/../Codec2-mod" CACHE PATH "Codec2-mod source tree (needed with Codec2-mod-neural)")
if(EXISTS "${C2NEURAL_DIR}/include/c2fargan.h" AND EXISTS "${C2MOD_DIR}/inc/codec2_mod.h")
    message(STATUS "neural receive voice: ${C2NEURAL_DIR}")
    file(GLOB C2MOD_SRC "${C2MOD_DIR}/src/*.c")
    set(OPUS "${C2NEURAL_DIR}/third_party/opus")
    add_library(c2f_obj OBJECT ${C2MOD_SRC} "${C2NEURAL_DIR}/src/c2fargan.c" "${C2NEURAL_DIR}/src/c2f_features.c"
                "${C2NEURAL_DIR}/model/fargan_data.c" "${OPUS}/dnn/fargan.c" "${OPUS}/dnn/nnet.c"
                "${OPUS}/dnn/nnet_default.c" "${OPUS}/dnn/parse_lpcnet_weights.c")
    target_include_directories(c2f_obj PRIVATE "${C2MOD_DIR}/inc" "${C2NEURAL_DIR}/include" "${C2NEURAL_DIR}/src"
                               "${C2NEURAL_DIR}/model" "${OPUS}" "${OPUS}/dnn" "${OPUS}/celt" "${OPUS}/include")
    target_compile_definitions(c2f_obj PRIVATE SUPPRESS_PERF_WARNINGS)   # plain x86-64 (no AVX2): runs on any PC
    set(C2F_O "${CMAKE_CURRENT_BINARY_DIR}/c2fargan_private.o")
    add_custom_command(OUTPUT "${C2F_O}"
                       COMMAND "${CMAKE_LINKER}" -r -o "${C2F_O}.tmp" "$<TARGET_OBJECTS:c2f_obj>"
                       COMMAND "${CMAKE_OBJCOPY}" -w "--keep-global-symbol=c2f_*" "${C2F_O}.tmp" "${C2F_O}"
                       DEPENDS c2f_obj "$<TARGET_OBJECTS:c2f_obj>" COMMAND_EXPAND_LISTS VERBATIM)
    set_source_files_properties("${C2F_O}" PROPERTIES EXTERNAL_OBJECT TRUE GENERATED TRUE)
    target_sources(m17_core PRIVATE "${C2F_O}")
    set_source_files_properties(neural_rx.c PROPERTIES INCLUDE_DIRECTORIES "${C2NEURAL_DIR}/include"
                                COMPILE_DEFINITIONS M17_NEURAL)
else()
    message(STATUS "neural receive voice: off (Codec2-mod-neural and Codec2-mod not found, see C2NEURAL_DIR)")
endif()

add_executable(m17_cli m17_cli.c)
target_link_libraries(m17_cli PRIVATE m17_core)

add_executable(m17_test m17_test.c)
target_link_libraries(m17_test PRIVATE m17_core)

if(EXISTS "${CMAKE_CURRENT_LIST_DIR}/m17_gui.c")
    add_executable(m17_pc WIN32 m17_gui.c m17_pc.rc)
    target_link_libraries(m17_pc PRIVATE m17_core comctl32 shell32 setupapi)
    add_custom_command(TARGET m17_pc POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_directory
                       "${CMAKE_CURRENT_LIST_DIR}/hosts" "$<TARGET_FILE_DIR:m17_pc>/hosts")
    add_custom_command(TARGET m17_pc POST_BUILD COMMAND ${CMAKE_COMMAND} -E copy_directory
                       "${CMAKE_CURRENT_LIST_DIR}/eq" "$<TARGET_FILE_DIR:m17_pc>/eq")   # equalizers, one per radio
    target_link_options(m17_pc PRIVATE -municode)
endif()

foreach(t m17_core m17_cli m17_test m17_pc)
    if(TARGET ${t})
        target_compile_options(${t} PRIVATE -Wall -Wextra -Wno-unused-parameter)
        if(NOT t STREQUAL "m17_core")
            target_link_options(${t} PRIVATE -static)
        endif()
    endif()
endforeach()
