find_program(ELF2NRO elf2nro)
find_program(NACPTOOL nacptool)
find_program(BUILD_ROMFS build_romfs)
find_library(GLAPI_LIBRARY glapi REQUIRED)
find_library(EGL_LIBRARY EGL REQUIRED)

set(OS_DEFINES _GNU_SOURCE IOAPI_NO_64)
list(APPEND CORE_VFS_SRC ${CMAKE_SOURCE_DIR}/src/util/vfs/vfs-fd.c ${CMAKE_SOURCE_DIR}/src/util/vfs/vfs-dirent.c)
list(APPEND GUI_SRC ${CMAKE_CURRENT_SOURCE_DIR}/gui-font.c)

include_directories(AFTER ${OPENGLES3_INCLUDE_DIR} ${OPENGL_EGL_INCLUDE_DIR})

if(${CMAKE_BUILD_TYPE} STREQUAL Debug OR ${CMAKE_BUILD_TYPE} STREQUAL RelWithDebInfo)
	find_library(NOUVEAU_LIBRARY drm_nouveaud REQUIRED)
	list(APPEND OS_LIB nxd)
else()
	find_library(NOUVEAU_LIBRARY drm_nouveau REQUIRED)
	list(APPEND OS_LIB nx)
endif()
set(CORE_VFS_SRC ${CORE_VFS_SRC} PARENT_SCOPE)
set(OS_DEFINES ${OS_DEFINES} PARENT_SCOPE)
set(OS_LIB ${OS_LIB} PARENT_SCOPE)

if(BUILD_PERF)
	add_custom_target(${BINARY_NAME}-perf.nro ALL
	                  ${ELF2NRO} ../${BINARY_NAME}-perf ${BINARY_NAME}-perf.nro
	                  DEPENDS ${BINARY_NAME}-perf)
	install(FILES
		    ${CMAKE_CURRENT_BINARY_DIR}/${BINARY_NAME}-perf.nro
		    DESTINATION . COMPONENT ${BINARY_NAME}-perf)
endif()

add_executable(${BINARY_NAME}.elf ${GUI_SRC} ${PLATFORM_SRC} main.c)
if(GBLINK_COMPANION)
	file(GLOB_RECURSE GBLINK_ASSET_FILES "${CMAKE_CURRENT_SOURCE_DIR}/gblink-assets/*")
	target_sources(${BINARY_NAME}.elf PRIVATE gblink-companion.c gblink-store.c gblink-wire.c
	               gblink-device.c gblink-link.c gblink-play.c gblink-status.c gblink-gb.c gblink-tools.c
	               gblink-bank.c gblink-g3.c gblink-g12.c gblink-gbbank.c gblink-files.c gblink-ui.c gblink-home.c gblink-romlist.c gblink-celio.c gblink-celio-net.c gblink-celio-emu.c gblink-ws.c gblink-cjson.c
	               gblink-js.c gblink-gbemu.c gblink-gbonline.c gblink-usb.c gblink-usb2.c gblink-update.c)
	# QuickJS (quickjs-ng) runs the gblink.io games' own web clients (Game Boy online link)
	add_library(gblink-quickjs STATIC quickjs/quickjs.c quickjs/libregexp.c quickjs/libunicode.c quickjs/dtoa.c)
	target_compile_options(gblink-quickjs PRIVATE -O2 -w)
	target_compile_definitions(gblink-quickjs PRIVATE _GNU_SOURCE)
	target_include_directories(${BINARY_NAME}.elf PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/quickjs")
	target_link_libraries(${BINARY_NAME}.elf gblink-quickjs)
	set(GBLINK_ROMFS COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_CURRENT_SOURCE_DIR}/gblink-assets" romfs/)
	if(SWITCH2)
		set(GBLINK_NAME "GB-Link Companion")
	else()
		set(GBLINK_NAME "GB-Link Companion NX")
	endif()
	set(GBLINK_AUTHOR "Shinygati / mGBA")
	set(GBLINK_VERSION "1.0.0")
else()
	set(GBLINK_NAME "${PROJECT_NAME}")
	set(GBLINK_AUTHOR "endrift")
	set(GBLINK_VERSION "${VERSION_STRING}")
endif()
set_target_properties(${BINARY_NAME}.elf PROPERTIES COMPILE_DEFINITIONS "${OS_DEFINES};${FEATURE_DEFINES};${FUNCTION_DEFINES}")
if(DEFINED ENV{DEVKITPRO})
	set(GBLINK_PORTLIBS "$ENV{DEVKITPRO}/portlibs/switch")
else()
	set(GBLINK_PORTLIBS "/opt/devkitpro/portlibs/switch")
endif()
# mbedTLS for the Celio server (online link from a ROM)
target_include_directories(${BINARY_NAME}.elf PRIVATE ${GBLINK_PORTLIBS}/include)
target_link_libraries(${BINARY_NAME}.elf ${GBLINK_PORTLIBS}/lib/libmbedtls.a ${GBLINK_PORTLIBS}/lib/libmbedx509.a ${GBLINK_PORTLIBS}/lib/libmbedcrypto.a)
target_link_libraries(${BINARY_NAME}.elf ${BINARY_NAME} ${M_LIBRARY} ${EGL_LIBRARY} ${OPENGLES3_LIBRARY} ${GLAPI_LIBRARY} ${NOUVEAU_LIBRARY} stdc++ ${OS_LIB})

add_custom_command(OUTPUT control.nacp
                   COMMAND ${NACPTOOL} --create "${GBLINK_NAME}" "${GBLINK_AUTHOR}" "${GBLINK_VERSION}" control.nacp
                   DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/CMakeLists.txt")

add_custom_command(OUTPUT romfs.bin
                   COMMAND ${CMAKE_COMMAND} -E make_directory romfs
                   COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_SOURCE_DIR}/res/font-new.png" romfs/
                   COMMAND ${CMAKE_COMMAND} -E copy "${CMAKE_CURRENT_SOURCE_DIR}/fileassoc.cfg.in" romfs/
                   ${GBLINK_ROMFS}
                   COMMAND ${BUILD_ROMFS} romfs romfs.bin
                   COMMAND ${CMAKE_COMMAND} -E remove_directory romfs
               DEPENDS "${CMAKE_SOURCE_DIR}/res/font-new.png" "${CMAKE_CURRENT_SOURCE_DIR}/fileassoc.cfg.in" ${GBLINK_ASSET_FILES})

add_custom_target(${BINARY_NAME}.nro ALL
                  ${ELF2NRO} ${BINARY_NAME}.elf ${BINARY_NAME}.nro --romfs=romfs.bin --nacp=control.nacp --icon="${CMAKE_CURRENT_SOURCE_DIR}/icon.jpg"
                  DEPENDS ${BINARY_NAME}.elf control.nacp ${CMAKE_CURRENT_SOURCE_DIR}/icon.jpg romfs.bin)

install(TARGETS ${BINARY_NAME}.elf DESTINATION . COMPONENT ${BINARY_NAME}-dbg)
install(FILES ${CMAKE_CURRENT_BINARY_DIR}/${BINARY_NAME}.nro DESTINATION . COMPONENT ${BINARY_NAME}-switch)

add_executable(${BINARY_NAME}-cinema.elf EXCLUDE_FROM_ALL ${CMAKE_SOURCE_DIR}/src/platform/test/cinema-main.c cinema-switch.c)
set_target_properties(${BINARY_NAME}-cinema.elf PROPERTIES COMPILE_DEFINITIONS "${OS_DEFINES};${FEATURE_DEFINES};${FUNCTION_DEFINES};CINEMA_GL")
target_link_libraries(${BINARY_NAME}-cinema.elf ${BINARY_NAME} ${M_LIBRARY} ${EGL_LIBRARY} ${OPENGLES3_LIBRARY} ${GLAPI_LIBRARY} ${NOUVEAU_LIBRARY} stdc++ ${OS_LIB})

file(GLOB_RECURSE CINEMA_FILES "${CMAKE_SOURCE_DIR}/cinema/*")
add_custom_command(OUTPUT cinema-romfs.bin
                   COMMAND ${CMAKE_COMMAND} -E remove_directory cinema-romfs
                   COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_SOURCE_DIR}/cinema" cinema-romfs/cinema
                   COMMAND ${BUILD_ROMFS} cinema-romfs cinema-romfs.bin
                   COMMAND ${CMAKE_COMMAND} -E remove_directory cinema-romfs
                   DEPENDS ${CINEMA_FILES})
add_custom_command(OUTPUT cinema-control.nacp
                   COMMAND ${NACPTOOL} --create "${PROJECT_NAME} CInema" "endrift" "${VERSION_STRING}" cinema-control.nacp)
add_custom_target(${BINARY_NAME}-cinema.nro
                  ${ELF2NRO} ${BINARY_NAME}-cinema.elf ${BINARY_NAME}-cinema.nro --romfs=cinema-romfs.bin --nacp=cinema-control.nacp
                  DEPENDS ${BINARY_NAME}-cinema.elf cinema-romfs.bin cinema-control.nacp)
