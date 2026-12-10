function(check_scxml name status diagnostic chart)
  set(input "${CMAKE_CURRENT_BINARY_DIR}/${name}.scxml")
  set(output "${CMAKE_CURRENT_BINARY_DIR}/${name}.h")
  file(WRITE "${input}" "${chart}\n")
  execute_process(COMMAND "${SCXMLCC}" -o "${output}" "${input}"
    RESULT_VARIABLE result OUTPUT_VARIABLE stdout ERROR_VARIABLE stderr)
  if(NOT "${result}" STREQUAL "${status}" OR NOT "${stderr}" MATCHES "${diagnostic}")
    message(FATAL_ERROR "${name}: expected status ${status} and diagnostic '${diagnostic}', got ${result}:\n${stdout}${stderr}")
  endif()
endfunction()

set(scxml "<scxml xmlns='http://www.w3.org/2005/07/scxml' version='1.0'>")
set(initial "<initial><transition target='child'/></initial>")
set(children "<state id='other'/><state id='child'/></state></scxml>")

check_scxml(initial_attribute 0 "^$" "${scxml}<state id='parent' initial='child'>${children}")
check_scxml(initial_child 0 "^$" "${scxml}<state id='parent'>${initial}${children}")
check_scxml(initial_conflict 1 "state 'parent' cannot have both" "${scxml}<state id='parent' initial='other'>${initial}${children}")
