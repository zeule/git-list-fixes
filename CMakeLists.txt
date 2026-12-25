cmake_minimum_required(VERSION 3.30 FATAL_ERROR)

project(git-list-fixes)

include(CTest)

add_subdirectory(src)

if (BUILD_TESTING AND NOT WIN32)
	add_subdirectory(tests)
endif()
