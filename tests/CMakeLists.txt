find_program(BASH_EXECUTABLE bash REQUIRED)

set(test_cases basic blacklist notes path repository reverts tag-set)

# Every function test_<name>() in the files below becomes the CTest case <file>.<name>
foreach(suite IN LISTS test_cases)
	set(suite_file ${CMAKE_CURRENT_SOURCE_DIR}/${suite}.sh)
	set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${suite_file})

	file(STRINGS ${suite_file} test_functions REGEX "^test_[A-Za-z0-9_]+\\(\\)")
	if (NOT test_functions)
		message(FATAL_ERROR "No tests found in ${suite_file}")
	endif()

	foreach(test_function IN LISTS test_functions)
		string(REGEX REPLACE "^test_([A-Za-z0-9_]+).*" "\\1" test_name "${test_function}")
		add_test(
			NAME ${suite}.${test_name}
			COMMAND ${BASH_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/run-test.sh
				$<TARGET_FILE:git-list-fixes> ${suite_file} test_${test_name}
		)
		set_tests_properties(${suite}.${test_name} PROPERTIES TIMEOUT 30)
	endforeach()
endforeach()
