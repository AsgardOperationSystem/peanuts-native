# Asgard OS (AYN Thor, Linux aarch64, glibc): the Android host (android/host/CMakeLists.txt) built for Linux with the same sources.
# The Android code is compiled as it is, with __ANDROID__ defined, against asgard/shim: stand-in headers for the NDK APIs it uses and
# asgard/shim/*.c, which implements them on Linux (AAudio on SDL3, AMediaCodec on libavcodec, ANativeWindow over an SDL window, logging to stderr).
# The front end (asgard/peanuts_linux.c) is the executable: it opens the SDL window, forwards the pad to the host's launcher interface
# (nxhost_input_*), and runs nxhost_main on its own thread, as the APK's nxlaunch.c does.
#   asgard/build-thor.sh            (in Asgard's build container) -> build-thor/peanuts-linux, build-thor/libnxhost.so
cmake_minimum_required(VERSION 3.22)
project(nxhost_asgard C CXX ASM)

# NX_GENERIC_HOST (the default since 0.2.x): one host for every game, which loads the game's profile.bin at run time (DM_PROFILE_PATH; dm/peanuts/profile,
# as the APK's -PnxGenericHost=true), so a game needs no compiler on the device. -DGAME=<title ID> with it OFF builds the old host with one profile compiled in
option(NX_GENERIC_HOST "one host for every game (profile.bin at run time)" ON)
if(NOT NX_GENERIC_HOST AND NOT GAME)
  message(FATAL_ERROR "GAME is not set: -DGAME=<base game title ID> (the profiles are in dm/games), or -DNX_GENERIC_HOST=ON")
endif()
find_package(Python3 REQUIRED COMPONENTS Interpreter)

get_filename_component(ROOT "${CMAKE_CURRENT_SOURCE_DIR}/.." ABSOLUTE)
set(AHOST ${ROOT}/android/host)
set(HOST ${ROOT}/dm/host)
set(GFX ${ROOT}/dm/gfx)
set(TP ${ROOT}/dm/third_party)
set(GEN ${CMAKE_CURRENT_BINARY_DIR}/gen)
set(SHIM ${CMAKE_CURRENT_SOURCE_DIR}/shim)

# Mach-O assembly → ELF assembly, as android/host does
set(ASM_IN ${HOST}/entry.S ${GFX}/nvn/nvn_entry.S ${GFX}/nvn/nvn_thunks.S)
set(ASM_OUT)
foreach(s ${ASM_IN})
  get_filename_component(n ${s} NAME_WE)
  set(o ${GEN}/asm/${n}.S)
  add_custom_command(OUTPUT ${o}
    COMMAND ${Python3_EXECUTABLE} ${AHOST}/macho_asm_to_elf.py ${s} ${o}
    DEPENDS ${s} ${AHOST}/macho_asm_to_elf.py)
  list(APPEND ASM_OUT ${o})
endforeach()

# The host's sources: android/host's list
file(GLOB HOST_C CONFIGURE_DEPENDS ${HOST}/*.c)
list(REMOVE_ITEM HOST_C ${HOST}/hle_movie_avc.c)
list(APPEND HOST_C ${HOST}/plat/plat_android.c ${HOST}/plat/movie_avc_android.c ${HOST}/plat/front_android.c)
set(NX_COOP_VENDOR_DIR "${ROOT}/dm/peanuts/coop")
set(NX_COOP_VENDOR 0)
if(EXISTS "${NX_COOP_VENDOR_DIR}/coop.h")
  foreach(part ldn vnet mpnet plat auth disc)
    list(APPEND HOST_C "${NX_COOP_VENDOR_DIR}/coop_${part}.c")
  endforeach()
  set(NX_COOP_VENDOR 1)
endif()
file(GLOB HOST_ANDROID_C CONFIGURE_DEPENDS ${HOST}/android/*.c)
list(APPEND HOST_C ${HOST_ANDROID_C})
foreach(p peanuts peanuts_nup peanuts_services peanuts_graph peanuts_frametime peanuts_audiosync peanuts_audiovoice peanuts_gpufloor peanuts_amiibo
          peanuts_shaderwatch peanuts_local)
  list(APPEND HOST_C ${ROOT}/dm/peanuts/${p}.c)
endforeach()
set(NSP_C ${ROOT}/dm/peanuts/peanuts_nsp.c ${ROOT}/dm/peanuts/import/nx_nca.c ${ROOT}/dm/peanuts/import/nx_crypto.c ${ROOT}/dm/peanuts/import/nx_lz4.c)
set_source_files_properties(${NSP_C} PROPERTIES COMPILE_OPTIONS -O2)
list(APPEND HOST_C ${NSP_C})
file(GLOB PN_NET_C CONFIGURE_DEPENDS ${ROOT}/dm/peanuts/net/*.c)   # online play (PN_ONLINE=1, dm/peanuts/net) with Mbed TLS, as android/host
file(GLOB PN_MBEDTLS_C CONFIGURE_DEPENDS ${ROOT}/dm/peanuts/third_party/mbedtls/library/*.c)
set_source_files_properties(${PN_MBEDTLS_C} PROPERTIES COMPILE_OPTIONS "-O2;-w")
set_source_files_properties(${PN_NET_C} ${PN_MBEDTLS_C} PROPERTIES INCLUDE_DIRECTORIES "${ROOT}/dm/peanuts/third_party/mbedtls/include;${ROOT}/dm/peanuts/net" COMPILE_DEFINITIONS "MBEDTLS_USER_CONFIG_FILE=\"pn_mbedtls_config.h\"")
list(APPEND HOST_C ${PN_NET_C} ${PN_MBEDTLS_C})
add_subdirectory(${ROOT}/dm/peanuts/rt ${CMAKE_CURRENT_BINARY_DIR}/peanuts_rt)
file(GLOB GFX_C CONFIGURE_DEPENDS ${GFX}/*.c ${GFX}/nvn/*.c ${GFX}/tex/*.c ${GFX}/vk_android/*.c ${GFX}/vk_android/lsfg/*.c)
# The stand-ins for the NDK
file(GLOB SHIM_C CONFIGURE_DEPENDS ${SHIM}/*.c)

file(GLOB_RECURSE VPX_C CONFIGURE_DEPENDS ${TP}/libvpx/*.c)
add_library(vpx STATIC ${VPX_C})
target_include_directories(vpx PRIVATE ${TP}/libvpx ${TP}/libvpx/config)
target_compile_options(vpx PRIVATE -O2 -w -fPIC)
add_library(zstddec STATIC ${TP}/zstd/zstddeclib.c)
target_compile_options(zstddec PRIVATE -O2 -w -fvisibility=hidden -fPIC)
file(GLOB DAV1D_C CONFIGURE_DEPENDS ${TP}/dav1d/src/*.c ${TP}/dav1d/config/tmpl/*.c)
list(FILTER DAV1D_C EXCLUDE REGEX "_tmpl\\.c$")
list(APPEND DAV1D_C ${TP}/dav1d/src/arm/cpu.c)
file(GLOB DAV1D_S CONFIGURE_DEPENDS ${TP}/dav1d/src/arm/64/*.S)
list(FILTER DAV1D_S EXCLUDE REGEX "(_tmpl|/util)\\.S$")
add_library(dav1d STATIC ${DAV1D_C} ${DAV1D_S})
target_include_directories(dav1d PRIVATE ${AHOST}/dav1d_config ${TP}/dav1d ${TP}/dav1d/include ${TP}/dav1d/config)
target_compile_options(dav1d PRIVATE -O2 -w -fvisibility=hidden -fPIC)
target_compile_definitions(dav1d PRIVATE _GNU_SOURCE)

if(NX_GENERIC_HOST)
  # android/host's nxhost_add_generic: dm/peanuts/profile's stand-ins under the names dm.h and vka_pso.c include, the run-time loader and the schema stamp
  set(PROFILE_DIR ${ROOT}/dm/peanuts/profile)
  set(PROFILE_INC ${GEN}/generic)
  configure_file(${PROFILE_DIR}/game_profile_generic.h ${PROFILE_INC}/game_profile.h COPYONLY)
  configure_file(${PROFILE_DIR}/vk_prewarm_seed_generic.h ${PROFILE_INC}/vk_prewarm_seed.h COPYONLY)
  set(SCHEMA_H ${GEN}/schema_stamp.h)
  add_custom_command(OUTPUT ${SCHEMA_H}
    COMMAND ${Python3_EXECUTABLE} ${PROFILE_DIR}/gen_runtime_profile.py schema-stamp ${SCHEMA_H}
    DEPENDS ${PROFILE_DIR}/gen_runtime_profile.py ${ROOT}/dm/games/game.py)
  add_library(nxhost SHARED ${HOST_C} ${GFX_C} ${SHIM_C} ${ASM_OUT} ${PROFILE_DIR}/profile_rt.c ${SCHEMA_H})
  target_include_directories(nxhost PRIVATE ${PROFILE_INC} ${GEN} ${PROFILE_DIR})
else()
  set(GAME_H ${GEN}/${GAME}/game_profile.h)
  add_custom_command(OUTPUT ${GAME_H}
    COMMAND ${Python3_EXECUTABLE} ${ROOT}/dm/games/game.py header ${GAME} ${GAME_H}
    DEPENDS ${ROOT}/dm/games/${GAME}/game.tsv ${ROOT}/dm/games/game.py)
  set(SEED_H ${GEN}/${GAME}/vk_prewarm_seed.h)
  add_custom_target(nxhost_seed COMMAND ${Python3_EXECUTABLE} ${ROOT}/dm/games/game.py seed ${GAME} ${SEED_H} BYPRODUCTS ${SEED_H})
  add_library(nxhost SHARED ${HOST_C} ${GFX_C} ${SHIM_C} ${ASM_OUT} ${GAME_H} ${SEED_H})
  add_dependencies(nxhost nxhost_seed)
  target_include_directories(nxhost PRIVATE ${GEN}/${GAME})
endif()
target_link_libraries(nxhost PRIVATE peanuts_rt)
set_target_properties(nxhost PROPERTIES LINKER_LANGUAGE CXX)
# The shim's headers first, and its Bionic stand-ins in every file (shim/bionic_compat.h)
target_include_directories(nxhost BEFORE PRIVATE ${SHIM}/include ${SHIM} ${CMAKE_BINARY_DIR}/jni)   # jni: build-thor.sh copies the JDK's jni.h there
target_include_directories(nxhost PRIVATE ${GFX}/nvn/include ${TP}/vulkan-headers/include ${TP}/libvpx ${TP}/libvpx/config ${TP}/dav1d/include
  ${TP}/stb_vorbis ${HOST} ${NX_COOP_VENDOR_DIR})
target_compile_definitions(nxhost PRIVATE __ANDROID__=1 __ANDROID_API__=33 ASGARD_LINUX=1 _GNU_SOURCE DM_NUP_ZSTD DM_NSP_DIRECT PN_AMIIBO
  NX_COOP_VENDOR=${NX_COOP_VENDOR} NX_LSFG)
target_compile_options(nxhost PRIVATE -include ${SHIM}/bionic_compat.h -O1 -g -Wall -Wno-unused-function -Wno-format -fvisibility=hidden)
file(GLOB VKA_C ${GFX}/vk_android/*.c)
set_source_files_properties(${VKA_C} PROPERTIES COMPILE_OPTIONS -O2)
target_link_options(nxhost PRIVATE -Wl,-Bsymbolic -Wl,--no-undefined -Wl,--error-limit=0 -Wl,--version-script=${CMAKE_CURRENT_SOURCE_DIR}/libnxhost.map)
target_link_libraries(nxhost PRIVATE vpx dav1d zstddec SDL3 avcodec avutil m dl z pthread)

# The front end
add_executable(peanuts-linux ${CMAKE_CURRENT_SOURCE_DIR}/peanuts_linux.c)
target_include_directories(peanuts-linux PRIVATE ${SHIM}/include ${SHIM} ${HOST})
target_compile_options(peanuts-linux PRIVATE -O2 -g -Wall)
target_link_libraries(peanuts-linux PRIVATE nxhost SDL3 pthread)
set_target_properties(peanuts-linux PROPERTIES BUILD_RPATH "$ORIGIN" INSTALL_RPATH "$ORIGIN")
