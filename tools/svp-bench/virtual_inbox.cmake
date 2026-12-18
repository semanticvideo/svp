# Compile the production inbox in the replay helper. Replace only its one
# real-time wait, so queue, ordering, and delivery changes are still exercised.
set(inbox_source "${PROJECT_SOURCE_DIR}/packages/svp-exec/src/scheduler_inbox.cpp")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${inbox_source}")
file(READ "${inbox_source}" inbox)
set(realtime_wait "  arrived_.wait_for(lock, timeout, [&] { return !events_.empty(); });")
string(FIND "${inbox}" "${realtime_wait}" wait_at)
if(wait_at EQUAL -1)
  message(FATAL_ERROR "Update svp-bench for the scheduler inbox's new wait implementation")
endif()
string(REPLACE "${realtime_wait}" [=[
  if (events_.empty()) {
    lock.unlock();
    advance_replay_clock(timeout);
    lock.lock();
  }
]=] inbox "${inbox}")
set(svp_bench_virtual_inbox "${CMAKE_CURRENT_BINARY_DIR}/replay_inbox.cpp")
file(CONFIGURE OUTPUT "${svp_bench_virtual_inbox}" CONTENT
  "#include <chrono>\nvoid advance_replay_clock(std::chrono::milliseconds timeout);\n${inbox}" @ONLY)
