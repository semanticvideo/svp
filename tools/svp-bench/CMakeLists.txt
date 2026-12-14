if(APPLE)
  find_package(nlohmann_json CONFIG REQUIRED)

  add_executable(svp-bench-capture native/capture.cpp)
  include(virtual_inbox.cmake)
  add_executable(svp-bench-replay native/replay.cpp "${svp_bench_virtual_inbox}")
  target_link_libraries(svp-bench-replay PRIVATE svp::progress)
  add_executable(svp-bench-tasks native/tasks.cpp
    ../svp-builder/src/workers/worker_model_view.cpp)
  foreach(helper IN ITEMS capture replay tasks)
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
  find_package(Python3 COMPONENTS Interpreter)
  if(Python3_Interpreter_FOUND)
    add_test(NAME svp-bench-python-tests
      COMMAND ${Python3_EXECUTABLE} -B -m unittest discover -s tests -v
      WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})
  endif()
endif()
