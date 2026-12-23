# Kingpin's programs and the registration of Kingpin's sources.
#
# Included from the top CMakeLists.txt after every upstream target exists. kpc-bsp, kpc-vis and kpc-light are built
# into the top of the build tree; upstream's programs, and maputil's library, are built only when named as a target.

set_target_properties(qbsp vis light bspinfo bsputil maputil libmaputil PROPERTIES EXCLUDE_FROM_ALL TRUE)

add_executable(kpc-bsp qbsp/kpc_bsp.cc)
target_link_libraries(kpc-bsp libqbsp)

# copy the shared libraries beside the program
add_custom_command(TARGET kpc-bsp POST_BUILD
	COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:TBB::tbb>" "$<TARGET_FILE_DIR:kpc-bsp>"
	COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:TBB::tbbmalloc>" "$<TARGET_FILE_DIR:kpc-bsp>")
copy_mingw_dlls(kpc-bsp)
add_loader_path_to_rpath(kpc-bsp)

add_executable(kpc-vis vis/kpc_vis.cc)
target_link_libraries(kpc-vis PRIVATE common libvis)

# copy the shared libraries beside the program
add_custom_command(TARGET kpc-vis POST_BUILD
	COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:TBB::tbb>" "$<TARGET_FILE_DIR:kpc-vis>"
	COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:TBB::tbbmalloc>" "$<TARGET_FILE_DIR:kpc-vis>")
copy_mingw_dlls(kpc-vis)
add_loader_path_to_rpath(kpc-vis)

add_executable(kpc-light light/kpc_light.cc)
target_link_libraries(kpc-light PRIVATE common liblight)

# copy the shared libraries beside the program, and the tbb12.dll in Embree's Windows release (found by light/)
add_custom_command(TARGET kpc-light POST_BUILD
	COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:embree>" "$<TARGET_FILE_DIR:kpc-light>"
	COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:TBB::tbb>" "$<TARGET_FILE_DIR:kpc-light>"
	COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:TBB::tbbmalloc>" "$<TARGET_FILE_DIR:kpc-light>")
if (NOT EMBREE_LICENSE STREQUAL EMBREE_LICENSE-NOTFOUND)
	add_custom_command(TARGET kpc-light POST_BUILD
		COMMAND ${CMAKE_COMMAND} -E copy_if_different "${EMBREE_LICENSE}" "$<TARGET_FILE_DIR:kpc-light>/LICENSE-embree.txt")
endif()
if (NOT EMBREE_TBB_DLL STREQUAL EMBREE_TBB_DLL-NOTFOUND)
	add_custom_command(TARGET kpc-light POST_BUILD
		COMMAND ${CMAKE_COMMAND} -E copy_if_different "${EMBREE_TBB_DLL}" "$<TARGET_FILE_DIR:kpc-light>")
endif()
copy_mingw_dlls(kpc-light)
add_loader_path_to_rpath(kpc-light)

# Kingpin's sources are built with the engine's warning set (its cmake/compiler.cmake), and without
# -Wignored-qualifiers, which upstream's common/polylib.hh trips in every file that includes it
if (MSVC)
	set(KPC_WARNINGS /W3 /wd4244 /wd4305 /wd4018 /wd4996 /wd4267)
else()
	set(KPC_WARNINGS -Wall -Wextra -Wno-sign-compare -Wno-unused-parameter -Wno-missing-field-initializers
		-Wno-missing-braces -Wno-ignored-qualifiers)
endif()
set_source_files_properties(qbsp/kpc_bsp.cc vis/kpc_vis.cc light/kpc_light.cc PROPERTIES COMPILE_OPTIONS "${KPC_WARNINGS}")

# Kingpin's sources in upstream's libraries
target_sources(common PRIVATE common/gamedef_kingpin.cc include/common/gamedef_kingpin.hh common/openlevel.cc include/common/openlevel.hh)
set_source_files_properties(common/gamedef_kingpin.cc common/openlevel.cc TARGET_DIRECTORY common PROPERTIES COMPILE_OPTIONS "${KPC_WARNINGS}")
# images above 8192 pixels per side are refused before they are decoded
target_compile_definitions(common PRIVATE STBI_MAX_DIMENSIONS=8192)

target_sources(libqbsp PRIVATE qbsp/kpc_qbsp.cc include/qbsp/kpc_qbsp.hh)
set_source_files_properties(qbsp/kpc_qbsp.cc TARGET_DIRECTORY libqbsp PROPERTIES COMPILE_OPTIONS "${KPC_WARNINGS}")

target_sources(liblight PRIVATE light/arghrad.cc light/arghrad_keys.cc include/light/arghrad.hh)
set_source_files_properties(light/arghrad.cc light/arghrad_keys.cc TARGET_DIRECTORY liblight PROPERTIES COMPILE_OPTIONS "${KPC_WARNINGS}")

if (TARGET tests)
	set(KPC_TEST_SOURCES tests/kingpin/kingpin_test.cc tests/kingpin/test_kingpin_engine.cc tests/kingpin/test_kingpin_openlevel.cc
		tests/kingpin/test_kingpin_gamedef.cc tests/kingpin/test_kingpin_limits.cc tests/kingpin/test_kingpin_onlyents.cc
		tests/kingpin/test_kingpin_parse.cc tests/kingpin/test_kingpin_qbsp.cc tests/kingpin/test_kingpin_textures.cc
		tests/kingpin/test_kingpin_light.cc tests/kingpin/test_kingpin_lightkeys.cc)
	target_sources(tests PRIVATE ${KPC_TEST_SOURCES} tests/kingpin/kingpin_test.hh)
	set_source_files_properties(${KPC_TEST_SOURCES} TARGET_DIRECTORY tests PROPERTIES COMPILE_OPTIONS "${KPC_WARNINGS}")
	# each Kingpin test writes its files in a folder of its own under the build tree
	set_source_files_properties(tests/kingpin/kingpin_test.cc TARGET_DIRECTORY tests PROPERTIES
		COMPILE_DEFINITIONS "KINGPIN_TEST_DIR=\"${CMAKE_BINARY_DIR}/kingpin-tests\"")
endif()
