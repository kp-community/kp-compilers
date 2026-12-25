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

target_sources(liblight PRIVATE light/arghrad.cc light/arghrad_keys.cc light/arghrad_bspx.cc light/arghrad_sky.cc light/arghrad_flat.cc include/light/arghrad.hh)
set_source_files_properties(light/arghrad.cc light/arghrad_keys.cc light/arghrad_bspx.cc light/arghrad_sky.cc light/arghrad_flat.cc TARGET_DIRECTORY liblight PROPERTIES COMPILE_OPTIONS "${KPC_WARNINGS}")

if (TARGET tests)
	set(KPC_TEST_SOURCES tests/kingpin/kingpin_test.cc tests/kingpin/test_kingpin_engine.cc tests/kingpin/test_kingpin_openlevel.cc
		tests/kingpin/test_kingpin_gamedef.cc tests/kingpin/test_kingpin_limits.cc tests/kingpin/test_kingpin_onlyents.cc
		tests/kingpin/test_kingpin_parse.cc tests/kingpin/test_kingpin_qbsp.cc tests/kingpin/test_kingpin_textures.cc
		tests/kingpin/test_kingpin_light.cc tests/kingpin/test_kingpin_lightkeys.cc tests/kingpin/test_kingpin_detail.cc
		tests/kingpin/test_kingpin_lightmaps.cc tests/kingpin/test_kingpin_lightgrid.cc tests/kingpin/test_kingpin_lightinput.cc)
	target_sources(tests PRIVATE ${KPC_TEST_SOURCES} tests/kingpin/kingpin_test.hh)
	set_source_files_properties(${KPC_TEST_SOURCES} TARGET_DIRECTORY tests PROPERTIES COMPILE_OPTIONS "${KPC_WARNINGS}")
	# each Kingpin test writes its files in a folder of its own under the build tree
	set_source_files_properties(tests/kingpin/kingpin_test.cc TARGET_DIRECTORY tests PROPERTIES
		COMPILE_DEFINITIONS "KINGPIN_TEST_DIR=\"${CMAKE_BINARY_DIR}/kingpin-tests\"")
endif()

# The release folder and archive, from the install component kpc: the three programs, the shared libraries they load
# (each installed as the file itself, under the name the programs ask for, not as a symbolic link) and the licence
# texts. The target kpc-archive installs the component into kp-compilers-VERSION-SYSTEM in the build tree and packs that
# folder beside it, as a .zip on Windows and a .tar.gz elsewhere. Upstream's install rules (component Unspecified) and
# its CPack configuration name upstream's programs, which are built only by name, and are not used.
install(TARGETS kpc-bsp kpc-vis kpc-light RUNTIME DESTINATION . COMPONENT kpc)
foreach (kpc_library embree TBB::tbb TBB::tbbmalloc)
	get_target_property(kpc_location ${kpc_library} IMPORTED_LOCATION_RELEASE)
	get_filename_component(kpc_name "${kpc_location}" NAME)
	get_filename_component(kpc_file "${kpc_location}" REALPATH)
	install(FILES "${kpc_file}" DESTINATION . RENAME "${kpc_name}" COMPONENT kpc)
endforeach()

# the licence texts, as THIRD-PARTY-NOTICES.md lists them: the repository's, the submodules', and those in the release
# archives of oneTBB (beside its lib/) and Embree (in its doc/, where light/ finds EMBREE_LICENSE)
install(FILES COPYING gpl_v3.txt README.md THIRD-PARTY-NOTICES.md DESTINATION . COMPONENT kpc)
foreach (kpc_submodule fmt jsoncpp pareto)
	install(FILES 3rdparty/${kpc_submodule}/LICENSE DESTINATION . RENAME LICENSE-${kpc_submodule}.txt COMPONENT kpc)
endforeach()
get_filename_component(kpc_tbb_root "${TBB_DIR}/../../.." ABSOLUTE)
install(FILES "${kpc_tbb_root}/LICENSE.txt" DESTINATION . RENAME LICENSE-onetbb.txt COMPONENT kpc)
install(FILES "${kpc_tbb_root}/third-party-programs.txt" DESTINATION . RENAME third-party-programs-onetbb.txt
	COMPONENT kpc)
install(FILES "${EMBREE_LICENSE}" DESTINATION . RENAME LICENSE-embree.txt COMPONENT kpc)
get_filename_component(kpc_embree_doc "${EMBREE_LICENSE}" DIRECTORY)
file(GLOB kpc_embree_notices "${kpc_embree_doc}/third-party-programs*.txt")
foreach (kpc_notice ${kpc_embree_notices})
	get_filename_component(kpc_name "${kpc_notice}" NAME)
	string(REPLACE "third-party-programs" "third-party-programs-embree" kpc_name "${kpc_name}")
	install(FILES "${kpc_notice}" DESTINATION . RENAME "${kpc_name}" COMPONENT kpc)
endforeach()

string(TOLOWER "${CMAKE_SYSTEM_NAME}-${CMAKE_SYSTEM_PROCESSOR}" kpc_system)
# a release tag kp-compilers-X.Y.Z gives kp-compilers-X.Y.Z-SYSTEM
string(REGEX REPLACE "^kp-compilers-" "" kpc_version "${GIT_DESCRIBE}")
set(kpc_archive "kp-compilers-${kpc_version}-${kpc_system}")
if (WIN32)
	set(kpc_archive_file "${kpc_archive}.zip")
	set(kpc_archive_pack cf "${kpc_archive_file}" --format=zip)
else()
	set(kpc_archive_file "${kpc_archive}.tar.gz")
	set(kpc_archive_pack czf "${kpc_archive_file}")
endif()
add_custom_target(kpc-archive
	COMMAND ${CMAKE_COMMAND} -E rm -rf "${kpc_archive}" "${kpc_archive_file}"
	COMMAND ${CMAKE_COMMAND} --install . --config $<CONFIG> --component kpc --prefix "${kpc_archive}"
	COMMAND ${CMAKE_COMMAND} -E tar ${kpc_archive_pack} -- "${kpc_archive}"
	WORKING_DIRECTORY "${CMAKE_BINARY_DIR}"
	COMMENT "Packing ${kpc_archive_file}"
	VERBATIM)
add_dependencies(kpc-archive kpc-bsp kpc-vis kpc-light)
