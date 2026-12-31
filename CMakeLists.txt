cmake_minimum_required(VERSION 3.14)
set(CMAKE_TOOLCHAIN_FILE "$ENV{VITASDK}/share/vita.toolchain.cmake" CACHE PATH "Toolchain file")
project(ib2_loader C CXX)
include("${VITASDK}/share/vita.cmake" REQUIRED)

# The so-loader base (v-atamanenko/soloader-boilerplate, MIT), fetched and patched by build.sh.
set(BASE "${CMAKE_SOURCE_DIR}/deps/soloader-boilerplate")

set(TITLEID "INFB00002")
set(DATA_PATH "ux0:data/ib2/")
add_definitions(-DDATA_PATH="${DATA_PATH}" -DSO_PATH="${DATA_PATH}libIB2.so"
                -DNDK_PORT -DUSE_SCELIBC_IO -DUSE_GLSL_SHADERS -DDEBUG_SOLOADER -DFALSOJNI_DEBUGLEVEL=4
                -D_GNU_SOURCE -D__POSIX_VISIBLE=999999)
set(VITA_MKSFOEX_FLAGS "-d ATTRIBUTE2=12")

# The Debug build adds "-O0" after our own flags, which switched every optimisation off
# (a movie picture took 106 ms to convert). Its other flags are kept.
set(CMAKE_C_FLAGS_DEBUG "-g -DDEBUG -D_DEBUG")
set(CMAKE_CXX_FLAGS_DEBUG "-g -DDEBUG -D_DEBUG")
set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -Wl,-q -mfloat-abi=softfp -std=gnu11 -O1 -g3 -fmacro-prefix-map=${CMAKE_SOURCE_DIR}/= -Wno-deprecated")
set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -Wl,-q -mfloat-abi=softfp -std=gnu++20 -O1 -g3 -fmacro-prefix-map=${CMAKE_SOURCE_DIR}/= -Wno-write-strings -Wno-psabi")

add_executable(ib2_loader
  source/main.c source/imports.c source/files.c source/dirs.c source/gfx.c source/trace.c source/textures.c source/gear.c source/java.c source/pthr.c source/logger.c source/alloc.c source/astc.c source/sound.c source/movie.c source/game.c source/watch.c source/controls.c source/keymenu.c
  ${BASE}/source/patch.c
  ${BASE}/source/reimpl/bits/_ctype.c
  ${BASE}/source/reimpl/errno.c ${BASE}/source/reimpl/io.c ${BASE}/source/reimpl/log.c
  ${BASE}/source/reimpl/mem.c ${BASE}/source/reimpl/sys.c ${BASE}/source/reimpl/time64.c
  ${BASE}/source/utils/dialog.c ${BASE}/source/utils/glutil.c ${BASE}/source/utils/utils.c
  ${BASE}/lib/falso_jni/FalsoJNI.c ${BASE}/lib/falso_jni/FalsoJNI_ImplBridge.c
  ${BASE}/lib/falso_jni/FalsoJNI_Logger.c ${BASE}/lib/falso_jni/converter.c
  ${BASE}/lib/sha1/sha1.c ${BASE}/lib/so_util/so_util.c)

target_include_directories(ib2_loader SYSTEM PUBLIC ${BASE}/lib ${BASE}/lib/vitagl/source)
target_include_directories(ib2_loader PUBLIC ${CMAKE_SOURCE_DIR}/source ${BASE}/source)

add_subdirectory(${BASE}/lib/libc_bridge ${CMAKE_BINARY_DIR}/lib/libc_bridge)
add_dependencies(ib2_loader SceLibcBridge)
add_subdirectory(${BASE}/lib/falso_ndk ${CMAKE_BINARY_DIR}/lib/falso_ndk)
add_dependencies(ib2_loader FalsoNDK)

target_link_libraries(ib2_loader
  FalsoNDK
  -Wl,--whole-archive pthread -Wl,--no-whole-archive
  OpenSLES sndfile mp3lame mpg123 opus vorbis ogg vorbisenc vorbisfile FLAC
  stdc++ ${BASE}/lib/vitagl/libvitaGL.a vitashark SceShaccCgExt taihen_stub SceShaccCg_stub
  z m ScePgf_stub mathneon kubridge_stub
  ${CMAKE_BINARY_DIR}/lib/libc_bridge/stubs/libSceLibcBridge_stub.a
  SceHid_stub SceTouch_stub SceMotion_stub SceAppMgr_stub SceAppUtil_stub SceAudio_stub
  SceAudioIn_stub SceCommonDialog_stub SceDisplay_stub SceKernelDmacMgr_stub SceFios2_stub
  SceAvPlayer_stub SceSysmodule_stub SceCtrl_stub SceGxm_stub ScePower_stub SceVshBridge_stub)

vita_create_self(eboot.bin ib2_loader UNSAFE NOASLR)
vita_create_vpk(ib2_loader.vpk ${TITLEID} eboot.bin
  VERSION "01.00" NAME "Infinity Blade II"
  FILE ${BASE}/extras/cpuinfo cpuinfo
       ${BASE}/extras/meminfo meminfo
       ${CMAKE_SOURCE_DIR}/assets/cpus cpus
       ${BASE}/extras/urandom urandom
       ${CMAKE_SOURCE_DIR}/assets/livearea/icon0.png sce_sys/icon0.png
       ${CMAKE_SOURCE_DIR}/assets/livearea/startup.png sce_sys/livearea/contents/startup.png
       ${CMAKE_SOURCE_DIR}/assets/livearea/bg0.png sce_sys/livearea/contents/bg0.png
       ${CMAKE_SOURCE_DIR}/assets/livearea/template.xml sce_sys/livearea/contents/template.xml)

set_source_files_properties(source/keymenu.c PROPERTIES COMPILE_DEFINITIONS "ASSETS=\"${CMAKE_SOURCE_DIR}/assets\""
                            COMPILE_OPTIONS "-O3" OBJECT_DEPENDS "${CMAKE_SOURCE_DIR}/assets/menufont.bin;${CMAKE_SOURCE_DIR}/assets/vita.bin")
set_source_files_properties(source/astc.c source/textures.c source/gear.c source/alloc.c source/movie.c source/sound.c PROPERTIES COMPILE_OPTIONS "-O3")
