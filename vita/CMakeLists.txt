cmake_minimum_required(VERSION 3.16)

if(NOT DEFINED CMAKE_TOOLCHAIN_FILE)
  if(NOT DEFINED ENV{VITASDK})
    set(ENV{VITASDK} "$ENV{HOME}/vitasdk")
  endif()
  set(CMAKE_TOOLCHAIN_FILE "$ENV{VITASDK}/share/vita.toolchain.cmake" CACHE PATH "VitaSDK toolchain")
endif()
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

project(uae4arm_vita C CXX ASM)
include("${VITASDK}/share/vita.cmake" REQUIRED)

set(ROOT ${CMAKE_CURRENT_SOURCE_DIR}/..)
get_filename_component(REPOSITORY ${ROOT} ABSOLUTE)
set(SRC ${ROOT}/src)

# Same object list as Makefile.common, minus the parts Vita replaces.
set(CORE
  akiko ar aros.rom audio autoconf blitfunc blittable blitter blkdev blkdev_cdimage
  bsdsocket calc cd32_fmv cd32_fmv_genlock cdrom cdtv cfgfile cia crc32 custom
  def_icons devices disk diskutil dlopen drawing events expansion fdi2raw filesys
  flashrom fpp fsdb fsdb_unix fsusage gayle gfxboard gfxutil hardfile hrtmon.rom ide
  inputdevice isofs keybuf main memory native2amiga rommgr rtc savestate scsi scsiemul
  statusline traps uaelib uaeresource zfile zfile_archive
  newcpu newcpu_common readcpu cpudefs cpustbl
  cpuemu_0 cpuemu_4 cpuemu_11 cpuemu_40 cpuemu_44
  jit/compemu jit/compemu_fpp jit/compstbl jit/compemu_support
  caps/caps_win32 md-pandora/support
   od-pandora/cda_play od-pandora/charset od-pandora/fsdb_host
  od-pandora/hardfile_pandora od-pandora/keyboard
  od-pandora/pandora_input od-pandora/writelog od-pandora/pandora
  od-pandora/pandora_filesys od-pandora/retro_gfx od-pandora/pandora_mem
  od-pandora/pandora_gui od-pandora/picasso96
  sd-retro/sound_retro_new)
list(TRANSFORM CORE PREPEND ${SRC}/)
list(TRANSFORM CORE APPEND .cpp)
set(ARCHIVERS
  7z/7zAlloc.cpp 7z/7zBuf.cpp 7z/7zCrc.cpp 7z/7zCrcOpt.cpp 7z/7zDec.cpp
  7z/7zIn.cpp 7z/7zStream.cpp 7z/Bcj2.cpp 7z/Bra.cpp 7z/Bra86.cpp
  7z/BraIA64.c 7z/Delta.c 7z/Lzma2Dec.cpp 7z/LzmaDec.cpp 7z/Sha256.c
  7z/Xz.cpp 7z/XzCrc64.c 7z/XzDec.c dms/crc_csum.cpp dms/getbits.cpp
  dms/maketbl.cpp dms/pfile.cpp dms/tables.cpp dms/u_deep.cpp dms/u_heavy.cpp
  dms/u_init.cpp dms/u_medium.cpp dms/u_quick.cpp dms/u_rle.cpp lha/crcio.cpp
  lha/dhuf.cpp lha/header.cpp lha/huf.cpp lha/larc.cpp lha/lhamaketbl.cpp
  lha/lharc.cpp lha/shuf.cpp lha/slide.cpp lha/uae_lha.cpp lha/util.cpp
  lzx/unlzx.cpp mp2/kjmp2.cpp wrp/warp.cpp zip/unzip.cpp)
list(TRANSFORM ARCHIVERS PREPEND ${SRC}/archivers/)

add_executable(uae4arm
  ${CORE} ${ARCHIVERS}
  ${SRC}/od-pandora/neon_helper.s
  ${ROOT}/libretro/core/libretro-core.cpp ${ROOT}/libretro/core/core-mapper.cpp
  ${ROOT}/libretro/core/graph.cpp ${ROOT}/libretro/core/vkbd.cpp
  main.cpp keyboard.cpp lang.cpp touchpad.cpp ui.cpp library.cpp machine.cpp whdload.cpp download.cpp threads.cpp uae_threads.cpp stubs.cpp bsdsocket_vita.cpp blockfile.cpp jit_memory.cpp)

target_include_directories(uae4arm PRIVATE
  ${CMAKE_CURRENT_SOURCE_DIR}/compat
  ${SRC} ${SRC}/od-pandora ${SRC}/include ${SRC}/archivers
  ${ROOT}/libretro/include ${ROOT}/libretro/core ${ROOT}/libretro/libco ${ROOT}/libretro ${ROOT} ${ROOT}/deps)

set_source_files_properties(download.cpp PROPERTIES
  COMPILE_DEFINITIONS CA_FILE="${CMAKE_CURRENT_SOURCE_DIR}/certs/cacert.pem"
  OBJECT_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/certs/cacert.pem)

set_source_files_properties(keyboard.cpp PROPERTIES
  COMPILE_DEFINITIONS KEYBOARD_FILE="${CMAKE_CURRENT_SOURCE_DIR}/keyboard.png"
  OBJECT_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/keyboard.png)

# No ARM_HAS_DIV: the Cortex-A9 has no hardware division.
target_compile_definitions(uae4arm PRIVATE
  _GNU_SOURCE __LIBRETRO__ CPU_arm PANDORA ARMV6T2 ARMV6_ASSEMBLY USE_ARMNEON PICASSO96
  WITH_INGAME_WARNING WITH_LOGGING)
target_compile_options(uae4arm PRIVATE
  -O2 -marm -mcpu=cortex-a9 -mfpu=neon -mfloat-abi=hard -fno-strict-aliasing -w
  -ffile-prefix-map=${ROOT}/= -ffile-prefix-map=${REPOSITORY}/=  # no local paths in the program
  $<$<COMPILE_LANGUAGE:C,CXX>:-include${CMAKE_CURRENT_SOURCE_DIR}/compat/vita_prefix.h>
  $<$<COMPILE_LANGUAGE:CXX>:-fpermissive>)
set_target_properties(uae4arm PROPERTIES CXX_STANDARD 11 CXX_EXTENSIONS ON)

# Only for download.cpp.
file(GLOB MBEDTLS ${CMAKE_CURRENT_SOURCE_DIR}/mbedtls/library/*.c)
add_library(mbedtls STATIC ${MBEDTLS})
target_include_directories(mbedtls PUBLIC ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/mbedtls/include)
target_compile_definitions(mbedtls PUBLIC MBEDTLS_CONFIG_FILE="download_tls.h")
target_compile_options(mbedtls PRIVATE -O2 -mcpu=cortex-a9 -mfpu=neon -mfloat-abi=hard -w
  -ffile-prefix-map=${ROOT}/= -ffile-prefix-map=${REPOSITORY}/=)

target_link_libraries(uae4arm
  mbedtls
  vita2d SceDisplay_stub SceGxm_stub SceSysmodule_stub SceCtrl_stub SceTouch_stub
  ScePgf_stub ScePvf_stub SceCommonDialog_stub SceAppMgr_stub SceAppUtil_stub ScePower_stub SceAudio_stub
  SceNet_stub SceNetCtl_stub SceRtc_stub
  freetype png jpeg bz2 z pthread m)

# vita-elf-create puts its tables behind the code and fails if less than some KB
# are free before the data. Use the standard linker script with a fixed gap.
execute_process(COMMAND ${CMAKE_CXX_COMPILER} -Wl,--verbose -nostdlib -x c++ /dev/null -o /dev/null
  OUTPUT_VARIABLE LD_SCRIPT ERROR_QUIET)
string(REGEX REPLACE ".*\n====+\n(.*)\n====+.*" "\\1" LD_SCRIPT "${LD_SCRIPT}")
string(REPLACE ". = DATA_SEGMENT_ALIGN" ". += 0x4000; . = DATA_SEGMENT_ALIGN" LD_GAP "${LD_SCRIPT}")
if(LD_GAP STREQUAL LD_SCRIPT)
  message(FATAL_ERROR "The linker script looks different than expected")
endif()
file(WRITE ${CMAKE_CURRENT_BINARY_DIR}/uae4arm.ld "${LD_GAP}")
target_link_libraries(uae4arm -Wl,-T,${CMAKE_CURRENT_BINARY_DIR}/uae4arm.ld)

set(VITA_MKSFOEX_FLAGS "${VITA_MKSFOEX_FLAGS} -d ATTRIBUTE2=12")
vita_create_self(uae4arm.self uae4arm UNSAFE)
set(SCE ${CMAKE_CURRENT_SOURCE_DIR}/sce_sys)
vita_create_vpk(VitaUAE-HD.vpk UAEA00001 uae4arm.self VERSION 00.95 NAME "VitaUAE HD"
  FILE ${SCE}/icon0.png sce_sys/icon0.png
  FILE ${SCE}/pic0.png sce_sys/pic0.png
  FILE ${SCE}/livearea/contents/bg.png sce_sys/livearea/contents/bg.png
  FILE ${SCE}/livearea/contents/startup.png sce_sys/livearea/contents/startup.png
  FILE ${SCE}/livearea/contents/template.xml sce_sys/livearea/contents/template.xml)
