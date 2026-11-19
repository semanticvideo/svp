# Runs a command and checks its exit status and output, for command-line
# tests that need both (PASS_REGULAR_EXPRESSION alone ignores the status).
#
#   cmake -DEXPECT_EXIT=<n|nonzero|any> [-DEXPECT_OUTPUT=<regex>]
#         [-DREJECT_OUTPUT=<regex>] -P expect_command.cmake -- <command> <args...>
#
# stdout and stderr are checked together. The test's ENVIRONMENT reaches the
# command.

set(command "")
set(after_separator FALSE)
math(EXPR last_argument "${CMAKE_ARGC} - 1")
foreach(index RANGE ${last_argument})
  if(after_separator)
    list(APPEND command "${CMAKE_ARGV${index}}")
  elseif("${CMAKE_ARGV${index}}" STREQUAL "--")
    set(after_separator TRUE)
  endif()
endforeach()
if(NOT command)
  message(FATAL_ERROR "expect_command.cmake: no command after --")
endif()

execute_process(COMMAND ${command}
                RESULT_VARIABLE status
                OUTPUT_VARIABLE output
                ERROR_VARIABLE output)

if(EXPECT_EXIT STREQUAL "nonzero")
  if(status EQUAL 0)
    message(FATAL_ERROR "expected a failure, the command succeeded:\n${output}")
  endif()
elseif(NOT EXPECT_EXIT STREQUAL "any")
  if(NOT status STREQUAL "${EXPECT_EXIT}")
    message(FATAL_ERROR "expected exit ${EXPECT_EXIT}, got ${status}:\n${output}")
  endif()
endif()
if(DEFINED EXPECT_OUTPUT AND NOT output MATCHES "${EXPECT_OUTPUT}")
  message(FATAL_ERROR "output does not match `${EXPECT_OUTPUT}`:\n${output}")
endif()
if(DEFINED REJECT_OUTPUT AND output MATCHES "${REJECT_OUTPUT}")
  message(FATAL_ERROR "output matches `${REJECT_OUTPUT}`:\n${output}")
endif()
