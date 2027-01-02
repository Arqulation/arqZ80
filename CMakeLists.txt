cmake_minimum_required(VERSION 3.13)
project(arqZ80 C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_EXTENSIONS ON)
if(NOT CMAKE_BUILD_TYPE)
	set(CMAKE_BUILD_TYPE Release)
endif()
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
add_compile_options(-Wall -Wextra -Wno-unused-parameter)

set(CORE_SOURCES
	src/spectrum/spectrum.c
	src/spectrum/snapshot.c
	src/spectrum/choose.c
	src/spectrum/directory.c
	src/cpc/cpc.c
	src/cpc/plus.c
	src/cpc/start.c
	src/zx81/zx81.c
	src/zx81/tape.c
	src/x1/x1.c
	src/x1/serial.c
	src/pc88/pc88.c
	src/pc88/cd.c
	src/pc88/mouse.c
	src/pc88/sub.c
	src/pc88/tape.c
	src/pc88/video.c
	src/pc88/sound.c
	src/sam/sam.c
	src/disksector.c
	src/computer.c
	src/cheats.c
	src/resample.c
)

if(CMAKE_SYSTEM_PROCESSOR MATCHES "^arm" AND NOT CMAKE_SYSTEM_PROCESSOR MATCHES "aarch64|arm64")
	include(CheckCSourceCompiles)
	check_c_source_compiles("#if !defined(__ARM_ARCH) || __ARM_ARCH < 7 || __ARM_ARCH_PROFILE == 'M'
#error not ARMv7-A or later
#endif
int main(void) { return 0; }" ARQ_Z80_THUMB2)
	# Thumb-2's smaller machine code improves i-cache locality and cuts the binary's size by about 20%
	if(ARQ_Z80_THUMB2)
		add_compile_options(-mthumb)
		add_link_options(-mthumb)
	endif()
endif()

# Arqulators, from the arqulators submodule (git submodule update --init): the shared Z80, AY-3-8910 and
# tape images, libretro.h and the core's options and on-screen keyboard, archive reading, and the app.
if(NOT EXISTS ${CMAKE_CURRENT_SOURCE_DIR}/arqulators/CMakeLists.txt)
	message(FATAL_ERROR "arqZ80 builds with the arqulators submodule: git submodule update --init")
endif()
add_subdirectory(arqulators)

add_library(arq_z80 STATIC ${CORE_SOURCES})
target_include_directories(arq_z80 PUBLIC src)
target_link_libraries(arq_z80 PUBLIC arqulators-z80 arqulators-ay8910 arqulators-opm arqulators-opn arqulators-opna arqulators-saa1099 arqulators-z80io arqulators-mc6845 arqulators-tape arqulators-floppy ZLIB::ZLIB m)
target_compile_options(arq_z80 PRIVATE -O3 -falign-functions=64)
include(CheckIPOSupported)
check_ipo_supported(RESULT ipo)
if(ipo)
	set_property(TARGET arq_z80 PROPERTY INTERPROCEDURAL_OPTIMIZATION TRUE)
endif()

# Runs games with no frontend (tests/specrun.c)
add_executable(specrun tests/specrun.c)
target_link_libraries(specrun arq_z80 m)
add_executable(cpcrun tests/cpcrun.c)
target_link_libraries(cpcrun arq_z80 m)
add_executable(zx81run tests/zx81run.c)
target_link_libraries(zx81run arq_z80 m)
add_executable(samrun tests/samrun.c)
target_link_libraries(samrun arq_z80 m)
add_executable(x1run tests/x1run.c)
target_link_libraries(x1run arq_z80 m)
add_executable(pc88run tests/pc88run.c)
target_include_directories(pc88run PRIVATE libretro)
target_link_libraries(pc88run arq_z80 arqulators-disc m)
# The X1 turbo's serial chip and mouse
add_executable(serialtest tests/serialtest.c)
target_link_libraries(serialtest arq_z80)
# The X1 turbo Z's colours, palette and bank memory
add_executable(x1ztest tests/x1ztest.c)
target_link_libraries(x1ztest arq_z80)
add_executable(cheatstest tests/cheatstest.c)
target_link_libraries(cheatstest arq_z80)
add_executable(szxtest tests/szxtest.c)
target_link_libraries(szxtest arq_z80 ZLIB::ZLIB m)
add_executable(whichtest tests/whichtest.c)
target_link_libraries(whichtest arq_z80 m)

# The libretro core, with Arqulators' libretro pieces (core options) and RetroArch's archive reading for
# games in a .zip or .7z (arqulators-archive)
add_library(arq_z80_libretro SHARED libretro/libretro.c)
if(ANDROID)
	set_target_properties(arq_z80_libretro PROPERTIES OUTPUT_NAME arq_z80_libretro_android)
endif()
target_link_libraries(arq_z80_libretro arq_z80 arqulators-disks arqulators-tapes arqulators-disc arqulators-libretro arqulators-archive ZLIB::ZLIB m)
set_target_properties(arq_z80_libretro PROPERTIES PREFIX "")
if(APPLE)
	# Apple's linker has no version script; it exports by name and refuses undefined names by itself
	target_link_options(arq_z80_libretro PRIVATE -Wl,-exported_symbol,_retro_*)
else()
	target_link_options(arq_z80_libretro PRIVATE -Wl,--version-script=${ARQULATORS_LINK_SCRIPT} -Wl,--no-undefined)
endif()

# arq_z80, the standalone app: Arqulators' (arqulators/app) with the core linked in, named by app.cmake
option(ARQ_Z80_APP "Build arq_z80, the standalone SDL2 app" OFF)
if(ARQ_Z80_APP)
	arqulators_app(arq_z80-app DESCRIPTOR ${CMAKE_CURRENT_SOURCE_DIR}/app.cmake
		SOURCES libretro/libretro.c app/hooks.c INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/libretro
		LIBS arq_z80 arqulators-disks arqulators-tapes arqulators-disc arqulators-libretro)
	target_compile_definitions(arq_z80-app PRIVATE ARQ_Z80_IN_APP)
endif()

# Drives the libretro core like a frontend and checks save states replay exactly
add_executable(coretest tests/coretest.c)
target_include_directories(coretest PRIVATE arqulators/libretro)
target_link_libraries(coretest ZLIB::ZLIB dl)
