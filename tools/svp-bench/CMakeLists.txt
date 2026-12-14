if(APPLE)
  find_package(nlohmann_json CONFIG REQUIRED)

  add_executable(svp-bench-capture native/capture.cpp)
  set(bench_helpers capture tasks)
  get_target_property(bench_exec_type svp-exec TYPE)
  if(bench_exec_type STREQUAL "STATIC_LIBRARY")
    include(virtual_inbox.cmake)
    add_executable(svp-bench-replay native/replay.cpp "${svp_bench_virtual_inbox}")
    target_link_libraries(svp-bench-replay PRIVATE svp::progress)
    list(APPEND bench_helpers replay)
  else()
    add_custom_target(svp-bench-replay
      COMMAND ${CMAKE_COMMAND} -E echo "svp-bench replay requires a static svp-exec (configure with BUILD_SHARED_LIBS=OFF)"
      COMMAND ${CMAKE_COMMAND} -E false
      VERBATIM)
  endif()
  add_executable(svp-bench-tasks native/tasks.cpp
    ../svp-builder/src/workers/worker_model_view.cpp)
  foreach(helper IN LISTS bench_helpers)
    target_include_directories(svp-bench-${helper} PRIVATE
      ${PROJECT_SOURCE_DIR}/packages/svp-exec/src
      ${PROJECT_SOURCE_DIR}/tools/svp-builder/src)
    target_link_libraries(svp-bench-${helper} PRIVATE svp::exec nlohmann_json::nlohmann_json)
  endforeach()
  target_link_libraries(svp-bench-capture PRIVATE svp::vision)
  target_link_libraries(svp-bench-tasks PRIVATE
    svp::builder svp::exec_worker svp::vision_tasks svp::audio_tasks
    svp::package svp::models)
endif()

if(BUILD_TESTING)
  find_package(Python3 3.12 COMPONENTS Interpreter)
  if(Python3_Interpreter_FOUND)
    add_test(NAME svp-bench-python-tests
      COMMAND ${Python3_EXECUTABLE} -B -m unittest discover -s tests -v
      WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})
    if(TARGET svp-bench-tasks)
      set_tests_properties(svp-bench-python-tests PROPERTIES
        ENVIRONMENT "SVP_BENCH_TASKS=$<TARGET_FILE:svp-bench-tasks>")
    endif()
  endif()
endif()
