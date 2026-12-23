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
