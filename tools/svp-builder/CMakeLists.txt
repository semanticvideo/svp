find_package(CLI11 CONFIG REQUIRED)
find_package(nlohmann_json CONFIG REQUIRED)
find_package(libzip CONFIG REQUIRED)
find_package(SQLite3 REQUIRED)

add_library(svp-builder-lib
  src/audio_stage.cpp
  src/audio_work_prefetch.cpp
  src/build_frame_plan.cpp
  src/build_pipeline.cpp
  src/build_pipeline_io.cpp
  src/capability_switches.cpp
  src/build_progress.cpp
  src/build_progress_catalog.cpp
  src/build_outputs.cpp
  src/build_participation.cpp
  src/build_run_report_json.cpp
  src/build_run_report_recorder.cpp
  src/build_stage_metadata.cpp
  src/build_thread_plan.cpp
  src/capture_provenance.cpp
  src/foundation_color_stage.cpp
  src/frame_scan_stage.cpp
  src/timeline_stage.cpp
  src/foundation_ocr_stage.cpp
  src/microphone_asr_stage.cpp
  src/build_interrupt.cpp
  src/model_cache_preflight.cpp
  src/embedding_coverage_check.cpp
  src/embedding_coverage_record.cpp
  src/embedding_coverage_switches.cpp
  src/embedding_categories/embedding_category_producers.cpp
  src/embedding_categories/embedding_unit_runs.cpp
  # One embedding join producer unit each.
  src/embedding_categories/transcript_chunk_embedding_producer.cpp
  src/embedding_categories/vision_lane_embedding_producer.cpp
  src/embedding_categories/scene_embedding_producer.cpp
  src/embedding_categories/entity_primary_crop_embedding_producer.cpp
  src/embedding_categories/speaker_voice_embedding_producer.cpp
  src/embedding_join_measure.cpp
  src/embedding_model_hashes.cpp
  src/face_model_hashes.cpp
  src/embedding_required_sources.cpp
  src/package_embedding_stage.cpp
  src/package_final_stages.cpp
  src/package_draft.cpp
  src/processor_provenance.cpp
  src/source_audio_decoders.cpp
  src/vision_stage_progress.cpp
  src/calibration/asr_lease_probe.cpp
  src/calibration/audio_capacity_workloads.cpp
  src/calibration/calibration_plan.cpp
  src/calibration/capacity_sweep.cpp
  src/calibration/dispatched_capacity_workloads.cpp
  src/calibration/ocr_capacity_calibration.cpp
  src/calibration/sherpa_library_naming.cpp
  src/calibration/speech_calibration_clip.cpp
  src/calibration/track_window_capacity_calibration.cpp
  src/engine/asr_batch_plan.cpp
  src/engine/audio_work_dispatch.cpp
  src/engine/build_assembly.cpp
  src/engine/build_audio_dispatch.cpp
  src/engine/build_inputs_digest.cpp
  src/engine/build_vision_dispatch.cpp
  src/engine/build_journal_session.cpp
  src/engine/build_task_graph.cpp
  src/engine/canonical_frames_codec.cpp
  src/engine/committed_stage_results.cpp
  src/engine/declined_lease_tally.cpp
  src/engine/embedding_build_identity.cpp
  src/engine/dispatch_scratch.cpp
  src/engine/distributed_audio_work.cpp
  src/engine/distributed_vision_work.cpp
  src/engine/frame_catalog_delta.cpp
  src/engine/frame_plan_extension.cpp
  src/engine/ocr_batch_observer.cpp
  src/engine/ocr_execution_policy.cpp
  src/engine/ocr_frame_batch_plan.cpp
  src/engine/produced_embeddings_codec.cpp
  src/engine/stage_output_access.cpp
  src/engine/stage_task_plan.cpp
  src/engine/stage_task_products.cpp
  src/engine/stage_task_registry.cpp
  src/engine/stage_tasks_audio.cpp
  src/engine/stage_tasks_embeddings.cpp
  src/engine/stage_tasks_foundation.cpp
  src/engine/stage_tasks_frame_scan.cpp
  src/engine/stage_tasks_timeline.cpp
  src/engine/stage_tasks_package.cpp
  src/engine/stage_tasks_svpi.cpp
  src/engine/stage_tasks_vision.cpp
  src/engine/staging_capture_check.cpp
  src/engine/staging_scope.cpp
  src/engine/local_load_executor.cpp
  src/engine/subtask_run.cpp
  src/engine/tracking_execution_policy.cpp
  src/engine/tracking_window_plan.cpp
  src/engine/tracking_window_progress.cpp
  src/engine/vision_lane_settings.cpp
  src/engine/vision_work_dispatch.cpp
  src/engine/whole_stage_scheduler_policy.cpp
  src/process_resources.cpp
  src/progress_renderer.cpp
  src/progress_stage_scope.cpp
  src/progress_timeline.cpp
  src/runtime_tools.cpp
  src/runtime_tools_json.cpp
  src/source_fingerprint_progress.cpp
  src/validation_error_text.cpp
  src/vision_plan_stage.cpp
  src/interlace/interlace_create.cpp
  src/interlace/interlace_pipeline_options.cpp
  src/interlace/svpi_draft_directory.cpp
  src/interlace/svpi_draft_publication.cpp
  src/interlace/svpi_publication.cpp
  src/interlace/svpi_strict_outcome.cpp
  src/interlace/interlace_validate.cpp
  src/interlace/interlace_inspect.cpp
  src/interlace/interlace_extract.cpp
  src/interlace/interlace_recombine.cpp
  src/transport/embedded_transport_embed.cpp
  src/transport/embed_step_journal.cpp
  src/transport/embedding_interrupt.cpp
  src/transport/embedded_output_preflight.cpp
  src/transport/embedded_transport_build.cpp
  src/transport/embedded_transport_extract.cpp
  src/transport/embedded_transport_strip.cpp
  src/transport/replacement_binding_media.cpp
  src/transport/transport_output_policy.cpp
  src/batch/batch_dispatch.cpp
  src/batch/build_batch.cpp
  src/batch/coordinator_slot.cpp
  src/batch/existing_output_check.cpp
  src/batch/video_build_parameters.cpp
  src/batch/video_build_run.cpp
  src/batch/video_build_run_options.cpp
  src/batch/video_placement.cpp
  src/interlace/interlace_batch_discovery.cpp
  src/interlace/interlace_batch_sidecar.cpp
  src/interlace/interlace_batch_output.cpp
  src/interlace/interlace_batch_embedded.cpp
  src/interlace/interlace_batch_item_options.cpp
  src/interlace/interlace_batch_create.cpp
  src/interlace/interlace_batch_scan.cpp
  src/interlace/interlace_batch_validate.cpp
  src/interlace/interlace_identity.cpp
  src/resize/cancellable_command.cpp
  src/resize/piece_commands.cpp
  src/resize/piece_plan.cpp
  src/resize/piece_task.cpp
  src/resize/resize_check.cpp
  src/resize/resize_encoder.cpp
  src/resize/resize_geometry.cpp
  src/resize/resized_source.cpp
  src/resize/source_packets.cpp
  src/resize/split_resize.cpp
)

add_library(svp::builder ALIAS svp-builder-lib)

target_include_directories(svp-builder-lib
  PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
  PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${CMAKE_CURRENT_SOURCE_DIR}/src/interlace
)

target_compile_features(svp-builder-lib PUBLIC cxx_std_20)

target_link_libraries(svp-builder-lib
  PUBLIC
    svp::exec
    svp::media
    svp::vision
    svp::progress
    svp::validation
  PRIVATE
    nlohmann_json::nlohmann_json
    svp::audio
    svp::audio_tasks
    svp::core
    svp::vision_tasks
    svp::models
    svp::package
    libzip::zip
)

add_dependencies(svp-builder-lib svp-runtime-resources)

# The command line itself, shared by svp-builder and the builder test host
# (tests/builder_test_host_main.cpp).
add_library(svp-builder-cli OBJECT
  src/cli/cli_main.cpp
  src/cli/cli_register.cpp
  src/cli/capability_switch_options.cpp
  src/cli/cli_build_options.cpp
  src/cli/cli_elapsed.cpp
  src/cli/cli_progress.cpp
  src/cli/cli_run_telemetry.cpp
  src/cli/cli_completion.cpp
  src/cli/probe_command.cpp
  src/cli/batch_coordinators_cli.cpp
  src/cli/build_batch_command.cpp
  src/cli/build_command.cpp
  src/cli/build_selected_output.cpp
  src/cli/distributed_cli.cpp
  src/cli/distributed_flags.cpp
  src/cli/diarize_command.cpp
  src/cli/diarize_replay_command.cpp
  src/cli/interlace_commands.cpp
  src/cli/transport_commands.cpp
  src/cli/interlace_output.cpp
  src/cli/main_dispatch.cpp
  src/cli/cli_runtime_tools.cpp
)

target_compile_features(svp-builder-cli PUBLIC cxx_std_20)

# Worker pairing and the worker agent (plan §3.3, §6): `workers pair|list|
# status|sync|unpair` and the launchd entry points `worker serve` /
# `worker --serve-fd`. Apple-only, like the remote transport they use.
if(APPLE)
  target_sources(svp-builder-cli PRIVATE
    src/batch/paired_video_builder.cpp
    src/batch/video_build_task.cpp
    src/workers/audio_calibration_runs.cpp
    src/workers/build_blob_release.cpp
    src/workers/builder_worker_tasks.cpp
    src/workers/calibration_store.cpp
    src/workers/capacity_record_support.cpp
    src/workers/cas_output_pins.cpp
    src/workers/coordinator_context.cpp
    src/workers/default_build_calibration.cpp
    src/workers/dispatched_calibration_runs.cpp
    src/workers/distributed_fleet.cpp
    src/workers/fleet_executors.cpp
    src/workers/worker_calibration.cpp
    src/workers/worker_preparation.cpp
    src/workers/fleet_pairing.cpp
    src/workers/ocr_calibration_runs.cpp
    src/workers/paired_piece_encoders.cpp
    src/workers/resize_piece_task.cpp
    src/workers/track_window_calibration_runs.cpp
    src/workers/ssh_session.cpp
    src/workers/source_relay.cpp
    src/workers/supply_progress.cpp
    src/workers/calibration_progress.cpp
    src/workers/worker_commands.cpp
    src/workers/worker_install.cpp
    src/workers/worker_model_view.cpp
    src/workers/worker_reach.cpp
    src/workers/worker_cap.cpp
    src/workers/worker_records.cpp
    src/workers/worker_restart.cpp
    src/workers/worker_supplies.cpp
    src/workers/workers_calibration_command.cpp
    src/workers/workers_cli.cpp
    src/workers/workers_fleet.cpp
    src/workers/workers_pair.cpp
    src/workers/workers_query.cpp
    src/workers/workers_unpair.cpp
  )
  target_link_libraries(svp-builder-cli PUBLIC svp::exec_worker svp::exec_remote svp::exec
                                             svp::models svp::vision_tasks svp::audio_tasks)
endif()

target_include_directories(svp-builder-cli PUBLIC
  ${CMAKE_CURRENT_SOURCE_DIR}/src
)

target_link_libraries(svp-builder-cli
  PUBLIC
    CLI11::CLI11
    svp::builder
    svp::audio
    svp::core
    svp::media
    svp::package
    svp::validation
)

add_executable(svp-builder src/main.cpp)
target_link_libraries(svp-builder PRIVATE svp-builder-cli)

if(BUILD_TESTING)
  # svp-builder with deterministic embedding inference, for command-line tests
  # over synthetic media that has no model bundles. svp-builder-test-host
  # publishes every draft; svp-builder-strict-test-host keeps the strict
  # validator's verdict (tests/builder_test_host_main.cpp).
  foreach(host_target IN ITEMS svp-builder-test-host svp-builder-strict-test-host)
    add_executable(${host_target}
      tests/builder_test_host_main.cpp
      tests/fake_embedding_generator.cpp
    )
    target_include_directories(${host_target} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests)
    target_link_libraries(${host_target} PRIVATE svp-builder-cli nlohmann_json::nlohmann_json)
  endforeach()
  target_compile_definitions(svp-builder-test-host PRIVATE
    SVP_BUILDER_TEST_HOST_ACCEPTS_EVERY_DRAFT=1)
  target_compile_definitions(svp-builder-strict-test-host PRIVATE
    SVP_BUILDER_TEST_HOST_ACCEPTS_EVERY_DRAFT=0)

  set(SVP_BUILDER_RUNTIME_RESOURCE_TEST_CWD
      "${CMAKE_CURRENT_BINARY_DIR}/runtime-resource-cwd")
  file(MAKE_DIRECTORY "${SVP_BUILDER_RUNTIME_RESOURCE_TEST_CWD}")

  add_executable(svp-builder-reference-model-ids-tests
    tests/reference_processor_model_ids_tests.cpp
  )

  add_executable(svp-builder-package-publication-tests tests/package_publication_tests.cpp)
  target_include_directories(svp-builder-package-publication-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
  target_compile_options(svp-builder-package-publication-tests PRIVATE -UNDEBUG)
  target_link_libraries(svp-builder-package-publication-tests PRIVATE svp::builder svp::validation svp::package)
  add_test(NAME svp-builder-package-publication-tests COMMAND svp-builder-package-publication-tests
           WORKING_DIRECTORY ${SVP_BUILDER_RUNTIME_RESOURCE_TEST_CWD})

  # A build's own failure while its workers are still being supplied. Skips in
  # a build without the model runtime, which never prepares workers.
  add_executable(svp-builder-distributed-build-failure-tests
    tests/distributed_build_failure_tests.cpp
    tests/fake_embedding_generator.cpp
  )
  target_include_directories(svp-builder-distributed-build-failure-tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${CMAKE_CURRENT_SOURCE_DIR}/tests
    ${CMAKE_SOURCE_DIR}/packages/svp-exec/tests
  )
  target_compile_features(svp-builder-distributed-build-failure-tests PRIVATE cxx_std_20)
  target_link_libraries(svp-builder-distributed-build-failure-tests PRIVATE
    svp::builder
    svp::exec
    svp::models
    svp::validation
    SQLite::SQLite3
  )
  add_test(NAME svp-builder-distributed-build-failure-tests
           COMMAND svp-builder-distributed-build-failure-tests
           WORKING_DIRECTORY ${SVP_BUILDER_RUNTIME_RESOURCE_TEST_CWD})
  set_tests_properties(svp-builder-distributed-build-failure-tests PROPERTIES
    SKIP_REGULAR_EXPRESSION "^Skipping:")
  # Its checks that decode video: also skips without ffmpeg and ffprobe
  # (tests/real_media_fixture.hpp). Runs alone: its fake supply gives a real
  # build a bounded time to reach its index, which other tests sharing the
  # cores can push past.
  add_test(NAME svp-builder-distributed-build-failure-real-media-tests
           COMMAND svp-builder-distributed-build-failure-tests --real-media
           WORKING_DIRECTORY ${SVP_BUILDER_RUNTIME_RESOURCE_TEST_CWD})
  set_tests_properties(svp-builder-distributed-build-failure-real-media-tests PROPERTIES
    SKIP_REGULAR_EXPRESSION "^Skipping:"
    RUN_SERIAL TRUE)

  # Decodes generated clips; skips without ffmpeg and ffprobe
  # (tests/real_media_fixture.hpp).
  add_executable(svp-builder-undecodable-audio-tests
    tests/undecodable_audio_tests.cpp
  )
  target_include_directories(svp-builder-undecodable-audio-tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${CMAKE_CURRENT_SOURCE_DIR}/tests
  )
  target_compile_features(svp-builder-undecodable-audio-tests PRIVATE cxx_std_20)
  target_link_libraries(svp-builder-undecodable-audio-tests PRIVATE
    svp::builder
    svp::media
    svp::models
    svp::vision
  )
  add_test(NAME svp-builder-undecodable-audio-tests
           COMMAND svp-builder-undecodable-audio-tests
           WORKING_DIRECTORY ${SVP_BUILDER_RUNTIME_RESOURCE_TEST_CWD})
  set_tests_properties(svp-builder-undecodable-audio-tests PROPERTIES
    SKIP_REGULAR_EXPRESSION "^Skipping:")

  # Decodes generated clips; skips without ffmpeg and ffprobe
  # (tests/real_media_fixture.hpp).
  add_executable(svp-builder-audio-start-offset-tests
    tests/audio_start_offset_tests.cpp
  )
  target_include_directories(svp-builder-audio-start-offset-tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${CMAKE_CURRENT_SOURCE_DIR}/tests
  )
  target_compile_features(svp-builder-audio-start-offset-tests PRIVATE cxx_std_20)
  target_link_libraries(svp-builder-audio-start-offset-tests PRIVATE
    svp::audio
    svp::builder
    svp::models
    svp::vision
  )
  add_test(NAME svp-builder-audio-start-offset-tests
           COMMAND svp-builder-audio-start-offset-tests
           WORKING_DIRECTORY ${SVP_BUILDER_RUNTIME_RESOURCE_TEST_CWD})
  set_tests_properties(svp-builder-audio-start-offset-tests PROPERTIES
    SKIP_REGULAR_EXPRESSION "^Skipping:")

  add_executable(svp-builder-pipeline-tests
    tests/build_pipeline_tests.cpp
    tests/fake_embedding_generator.cpp
  )

  add_executable(svp-builder-frame-plan-tests
    tests/build_frame_plan_tests.cpp
  )
  target_include_directories(svp-builder-frame-plan-tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
  )
  target_compile_features(svp-builder-frame-plan-tests PRIVATE cxx_std_20)
  target_link_libraries(svp-builder-frame-plan-tests
    PRIVATE
      svp::builder
      svp::vision
  )

  add_executable(svp-builder-ocr-frame-batch-plan-tests
    tests/ocr_frame_batch_plan_tests.cpp
  )
  target_include_directories(svp-builder-ocr-frame-batch-plan-tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
  )
  target_compile_features(svp-builder-ocr-frame-batch-plan-tests PRIVATE cxx_std_20)
  target_link_libraries(svp-builder-ocr-frame-batch-plan-tests
    PRIVATE
      svp::builder
      svp::exec
      svp::vision
      svp::vision_tasks
      nlohmann_json::nlohmann_json
  )
  add_test(NAME svp-builder-ocr-frame-batch-plan-tests
           COMMAND svp-builder-ocr-frame-batch-plan-tests)

  add_executable(svp-builder-cli-run-telemetry-tests
    tests/cli_run_telemetry_tests.cpp
    src/cli/cli_run_telemetry.cpp
  )
  target_include_directories(svp-builder-cli-run-telemetry-tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
  )
  target_compile_features(svp-builder-cli-run-telemetry-tests PRIVATE cxx_std_20)
  target_link_libraries(svp-builder-cli-run-telemetry-tests PRIVATE svp::builder)
  add_test(NAME svp-builder-cli-run-telemetry-tests COMMAND svp-builder-cli-run-telemetry-tests)

  add_executable(svp-builder-run-participation-tests
    tests/build_participation_tests.cpp
  )
  target_compile_features(svp-builder-run-participation-tests PRIVATE cxx_std_20)
  target_link_libraries(svp-builder-run-participation-tests PRIVATE svp::builder)
  add_test(NAME svp-builder-run-participation-tests COMMAND svp-builder-run-participation-tests)

  add_executable(svp-builder-video-placement-tests
    tests/video_placement_tests.cpp
  )
  target_include_directories(svp-builder-video-placement-tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
  )
  target_compile_features(svp-builder-video-placement-tests PRIVATE cxx_std_20)
  target_link_libraries(svp-builder-video-placement-tests PRIVATE svp::builder svp::exec)
  add_test(NAME svp-builder-video-placement-tests COMMAND svp-builder-video-placement-tests)
  add_test(NAME svp-builder-build-offers-coordinators COMMAND svp-builder build --help)
  set_tests_properties(svp-builder-build-offers-coordinators PROPERTIES
    PASS_REGULAR_EXPRESSION "--coordinators"
    ENVIRONMENT "SVP_MODEL_CACHE_DIR=${CMAKE_CURRENT_BINARY_DIR}/missing-model-cache")

  add_executable(svp-builder-resize-tests
    tests/resize_tests.cpp
  )
  target_include_directories(svp-builder-resize-tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
  )
  target_compile_features(svp-builder-resize-tests PRIVATE cxx_std_20)
  target_link_libraries(svp-builder-resize-tests
    PRIVATE
      svp::builder
      svp::exec
      svp::media
      svp::vision
  )
  add_test(NAME svp-builder-resize-tests COMMAND svp-builder-resize-tests)

  add_executable(svp-builder-split-resize-tests
    tests/split_resize_tests.cpp
  )
  target_include_directories(svp-builder-split-resize-tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
  )
  target_compile_features(svp-builder-split-resize-tests PRIVATE cxx_std_20)
  target_link_libraries(svp-builder-split-resize-tests
    PRIVATE
      nlohmann_json::nlohmann_json
      svp::builder
      svp::exec
      svp::media
      svp::vision
  )
  add_test(NAME svp-builder-split-resize-tests COMMAND svp-builder-split-resize-tests)

  # --max-resolution (resize/resized_source.hpp) on the one-video build commands.
  foreach(svp_max_resolution_command IN ITEMS "build" "interlace;create")
    string(REPLACE ";" "-" svp_max_resolution_test_name "${svp_max_resolution_command}")
    add_test(NAME svp-builder-${svp_max_resolution_test_name}-offers-max-resolution
             COMMAND svp-builder ${svp_max_resolution_command} --help)
    set_tests_properties(
      svp-builder-${svp_max_resolution_test_name}-offers-max-resolution PROPERTIES
      PASS_REGULAR_EXPRESSION "--max-resolution"
      ENVIRONMENT "SVP_MODEL_CACHE_DIR=${CMAKE_CURRENT_BINARY_DIR}/missing-model-cache")
  endforeach()

  # --max-workers as CLI11 parses it and SVP_MAX_WORKERS as a build reads it
  # (cli/distributed_flags.hpp): a cap alone does not make a build
  # distributed, and the variable counts only for a distributed build.
  add_executable(svp-builder-distributed-flags-tests
    tests/distributed_flags_tests.cpp
    src/cli/distributed_flags.cpp
  )
  target_include_directories(svp-builder-distributed-flags-tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
  )
  target_compile_features(svp-builder-distributed-flags-tests PRIVATE cxx_std_20)
  target_link_libraries(svp-builder-distributed-flags-tests PRIVATE CLI11::CLI11)
  add_test(NAME svp-builder-distributed-flags-tests
           COMMAND svp-builder-distributed-flags-tests)
  # The same through svp-builder, with exit statuses (tests/expect_command.cmake).
  set(svp_expect_command ${CMAKE_CURRENT_SOURCE_DIR}/tests/expect_command.cmake)
  set(svp_no_model_cache "SVP_MODEL_CACHE_DIR=${CMAKE_CURRENT_BINARY_DIR}/missing-model-cache")
  foreach(svp_flag_order IN ITEMS "--require-workers;3;--max-workers;2"
                                  "--max-workers;2;--require-workers;3")
    string(REPLACE ";" "-" svp_flag_order_name "${svp_flag_order}")
    add_test(NAME svp-builder-build-refuses${svp_flag_order_name}
             COMMAND ${CMAKE_COMMAND} -DEXPECT_EXIT=nonzero
                     "-DEXPECT_OUTPUT=--max-workers: --require-workers 3 asks for more workers than --max-workers 2"
                     -P ${svp_expect_command} --
                     $<TARGET_FILE:svp-builder> build in.mp4 --out out.svp ${svp_flag_order})
    set_tests_properties(svp-builder-build-refuses${svp_flag_order_name} PROPERTIES
      ENVIRONMENT "${svp_no_model_cache}")
  endforeach()
  add_test(NAME svp-builder-build-refuses-require-workers-above-env-max-workers
           COMMAND ${CMAKE_COMMAND} -DEXPECT_EXIT=2
                   "-DEXPECT_OUTPUT=SVP_MAX_WORKERS: --require-workers 3 asks for more workers than --max-workers 2"
                   -P ${svp_expect_command} --
                   $<TARGET_FILE:svp-builder> build in.mp4 --out out.svp --require-workers 3)
  set_tests_properties(svp-builder-build-refuses-require-workers-above-env-max-workers
    PROPERTIES ENVIRONMENT "${svp_no_model_cache};SVP_MAX_WORKERS=2")
  add_test(NAME svp-builder-build-refuses-malformed-env-max-workers-when-distributed
           COMMAND ${CMAKE_COMMAND} -DEXPECT_EXIT=2
                   "-DEXPECT_OUTPUT=SVP_MAX_WORKERS must be a whole number"
                   -P ${svp_expect_command} --
                   $<TARGET_FILE:svp-builder> build in.mp4 --out out.svp --distributed)
  set_tests_properties(svp-builder-build-refuses-malformed-env-max-workers-when-distributed
    PROPERTIES ENVIRONMENT "${svp_no_model_cache};SVP_MAX_WORKERS=2.5")
  add_test(NAME svp-builder-build-help-ignores-malformed-env-max-workers
           COMMAND ${CMAKE_COMMAND} -DEXPECT_EXIT=0 -DEXPECT_OUTPUT=--max-workers
                   -P ${svp_expect_command} -- $<TARGET_FILE:svp-builder> build --help)
  set_tests_properties(svp-builder-build-help-ignores-malformed-env-max-workers
    PROPERTIES ENVIRONMENT "${svp_no_model_cache};SVP_MAX_WORKERS=abc")
  add_test(NAME svp-builder-local-build-ignores-malformed-env-max-workers
           COMMAND ${CMAKE_COMMAND} -DEXPECT_EXIT=any -DREJECT_OUTPUT=SVP_MAX_WORKERS
                   -P ${svp_expect_command} --
                   $<TARGET_FILE:svp-builder> build in.mp4 --out out.svp)
  set_tests_properties(svp-builder-local-build-ignores-malformed-env-max-workers
    PROPERTIES ENVIRONMENT "${svp_no_model_cache};SVP_MAX_WORKERS=-1")
  # The other distributed commands read SVP_MAX_WORKERS the same way.
  foreach(svp_cap_case IN ITEMS "build-batch|build-batch;in;--out-dir;od"
                                "interlace-create|interlace;create;in.mp4;--out;out.svpi"
                                "interlace-create-batch|interlace;create-batch;in;--out-dir;od")
    string(REPLACE "|" ";" svp_cap_case "${svp_cap_case}")
    list(POP_FRONT svp_cap_case svp_cap_command_name)
    set(svp_cap_command ${svp_cap_case})
    add_test(NAME svp-builder-${svp_cap_command_name}-refuses-malformed-env-max-workers
             COMMAND ${CMAKE_COMMAND} -DEXPECT_EXIT=2
                     "-DEXPECT_OUTPUT=SVP_MAX_WORKERS must be a whole number"
                     -P ${svp_expect_command} --
                     $<TARGET_FILE:svp-builder> ${svp_cap_command} --distributed)
    set_tests_properties(svp-builder-${svp_cap_command_name}-refuses-malformed-env-max-workers
      PROPERTIES ENVIRONMENT "${svp_no_model_cache};SVP_MAX_WORKERS=2.5")
  endforeach()
  # A peers file is checked before any command runs, by flag or environment
  # (macOS only: the option exists where the worker fleet does).
  if(APPLE)
    set(svp_malformed_peers ${CMAKE_CURRENT_BINARY_DIR}/malformed-peers)
    file(WRITE ${svp_malformed_peers} "10.0.0.1 worker=w port=nine\n")
    # Not writable by others whatever the umask, so only the bad port refuses it.
    file(CHMOD ${svp_malformed_peers} PERMISSIONS OWNER_READ OWNER_WRITE GROUP_READ WORLD_READ)
    add_test(NAME svp-builder-refuses-missing-peers-file
             COMMAND ${CMAKE_COMMAND} -DEXPECT_EXIT=nonzero
                     "-DEXPECT_OUTPUT=cannot read peers file"
                     -P ${svp_expect_command} --
                     $<TARGET_FILE:svp-builder> --peers-file ${CMAKE_CURRENT_BINARY_DIR}/no-peers
                     workers list)
    add_test(NAME svp-builder-refuses-malformed-peers-file-naming-its-line
             COMMAND ${CMAKE_COMMAND} -DEXPECT_EXIT=nonzero
                     "-DEXPECT_OUTPUT=line 1: port must be given once"
                     -P ${svp_expect_command} --
                     $<TARGET_FILE:svp-builder> --peers-file ${svp_malformed_peers} workers list)
    add_test(NAME svp-builder-refuses-missing-env-peers-file
             COMMAND ${CMAKE_COMMAND} -DEXPECT_EXIT=nonzero
                     "-DEXPECT_OUTPUT=cannot read peers file"
                     -P ${svp_expect_command} --
                     $<TARGET_FILE:svp-builder> build in.mp4 --out out.svp)
    set_tests_properties(svp-builder-refuses-missing-env-peers-file PROPERTIES
      ENVIRONMENT "${svp_no_model_cache};SVP_PEERS_FILE=${CMAKE_CURRENT_BINARY_DIR}/no-peers")
    # worker records prints only lines a peers file takes: an IP address, never
    # a host name, checked before the worker's state is read.
    foreach(svp_records_address IN ITEMS "worker.example.net" "#none" "10.0.0.1 x"
                                     "10.0.0.1 port=1234" "10.0.0.1#c")
      string(MAKE_C_IDENTIFIER "address-${svp_records_address}" svp_records_case)
      add_test(NAME svp-builder-worker-records-refuses-${svp_records_case}
               COMMAND ${CMAKE_COMMAND} -DEXPECT_EXIT=2
                       "-DEXPECT_OUTPUT=--address must be an IPv4 or IPv6 address"
                       -P ${svp_expect_command} --
                       $<TARGET_FILE:svp-builder> worker records
                       --root ${CMAKE_CURRENT_BINARY_DIR}/no-worker-root
                       --address "${svp_records_address}")
    endforeach()
    # An IPv6 address with a zone passes the check; the missing worker fails next.
    add_test(NAME svp-builder-worker-records-takes-ipv6-with-zone
             COMMAND ${CMAKE_COMMAND} -DEXPECT_EXIT=nonzero "-DEXPECT_OUTPUT=no worker id"
                     "-DREJECT_OUTPUT=--address must be"
                     -P ${svp_expect_command} --
                     $<TARGET_FILE:svp-builder> worker records
                     --root ${CMAKE_CURRENT_BINARY_DIR}/no-worker-root --address fe80::1%lo0)
  endif()
  add_test(NAME svp-builder-build-rejects-max-resolution-below-raster
           COMMAND svp-builder build in.mp4 --out out.svp --max-resolution 639)
  set_tests_properties(svp-builder-build-rejects-max-resolution-below-raster PROPERTIES
    PASS_REGULAR_EXPRESSION "--max-resolution: Value 639 not in range"
    ENVIRONMENT "SVP_MODEL_CACHE_DIR=${CMAKE_CURRENT_BINARY_DIR}/missing-model-cache")

  add_executable(svp-builder-capability-switches-tests
    tests/capability_switches_tests.cpp
  )
  target_include_directories(svp-builder-capability-switches-tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
  )
  target_compile_features(svp-builder-capability-switches-tests PRIVATE cxx_std_20)
  target_link_libraries(svp-builder-capability-switches-tests
    PRIVATE
      svp::builder
      svp::exec
      nlohmann_json::nlohmann_json
  )
  add_test(NAME svp-builder-capability-switches-tests
           COMMAND svp-builder-capability-switches-tests)
  # Every capability switch through every adapter that hands build settings on.
  add_executable(svp-builder-capability-switch-routes-tests
    tests/capability_switch_routes_tests.cpp
    src/cli/capability_switch_options.cpp
    src/cli/cli_build_options.cpp
  )
  target_include_directories(svp-builder-capability-switch-routes-tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
  )
  target_compile_features(svp-builder-capability-switch-routes-tests PRIVATE cxx_std_20)
  target_link_libraries(svp-builder-capability-switch-routes-tests
    PRIVATE
      svp::builder
      svp::package
      svp::validation
      CLI11::CLI11
  )
  if(APPLE)
    # cli_context.hpp declares the worker commands' options.
    target_link_libraries(svp-builder-capability-switch-routes-tests PRIVATE svp::exec_worker)
  endif()
  add_test(NAME svp-builder-capability-switch-routes-tests
           COMMAND svp-builder-capability-switch-routes-tests)
  # Every capability switch offered on every build command, and only on or off.
  # Defaults and parsing are checked through the options themselves
  # (capability_switch_routes_tests.cpp).
  foreach(svp_switch_command IN ITEMS "build" "build-batch" "interlace;create"
                                      "interlace;create-batch")
    string(REPLACE ";" "-" svp_switch_test_name "${svp_switch_command}")
    foreach(svp_switch IN ITEMS "transcript-chunk-embeddings" "scene-embeddings"
                                "entity-crop-embeddings" "voice-embeddings")
      add_test(NAME svp-builder-${svp_switch_test_name}-offers-${svp_switch}
               COMMAND svp-builder ${svp_switch_command} --help)
      set_tests_properties(svp-builder-${svp_switch_test_name}-offers-${svp_switch} PROPERTIES
        PASS_REGULAR_EXPRESSION "--${svp_switch}"
        ENVIRONMENT "SVP_MODEL_CACHE_DIR=${CMAKE_CURRENT_BINARY_DIR}/missing-model-cache")
    endforeach()
  endforeach()
  # A value other than on or off stops at argument parsing, with CLI11's
  # validation exit status (CLI::ExitCodes::ValidationError), for every switch.
  set(svp_cli_validation_exit 105)
  foreach(svp_switch IN ITEMS "transcript-chunk-embeddings" "scene-embeddings"
                              "entity-crop-embeddings" "voice-embeddings")
    add_test(NAME svp-builder-build-rejects-${svp_switch}-value
             COMMAND ${CMAKE_COMMAND} -DEXPECT_EXIT=${svp_cli_validation_exit}
                     -P ${svp_expect_command} --
                     $<TARGET_FILE:svp-builder> build in.mp4 --out out.svp --${svp_switch} maybe)
    set_tests_properties(svp-builder-build-rejects-${svp_switch}-value PROPERTIES
      ENVIRONMENT "${svp_no_model_cache}")
  endforeach()

  add_executable(svp-builder-batch-tests
    tests/batch_tests.cpp
  )
  target_include_directories(svp-builder-batch-tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
  )
  target_compile_features(svp-builder-batch-tests PRIVATE cxx_std_20)
  target_link_libraries(svp-builder-batch-tests
    PRIVATE
      svp::builder
      svp::exec
      svp::models
      nlohmann_json::nlohmann_json
  )
  add_test(NAME svp-builder-batch-tests COMMAND svp-builder-batch-tests)

  add_executable(svp-builder-dispatched-work-tests
    tests/dispatched_work_tests.cpp
  )
  target_include_directories(svp-builder-dispatched-work-tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
  )
  target_compile_features(svp-builder-dispatched-work-tests PRIVATE cxx_std_20)
  target_link_libraries(svp-builder-dispatched-work-tests
    PRIVATE
      svp::builder
      svp::audio
      svp::audio_tasks
      svp::exec
      svp::media
      svp::models
      svp::package
      svp::vision
      svp::vision_tasks
      nlohmann_json::nlohmann_json
  )
  add_test(NAME svp-builder-dispatched-work-tests
           COMMAND svp-builder-dispatched-work-tests)

  foreach(embedding_join_test IN ITEMS entity_crop_dispatch embedding_unit_runs)
    string(REPLACE "_" "-" embedding_join_test_name ${embedding_join_test})
    set(embedding_join_target svp-builder-${embedding_join_test_name}-tests)
    add_executable(${embedding_join_target} tests/${embedding_join_test}_tests.cpp)
    target_include_directories(${embedding_join_target} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_compile_features(${embedding_join_target} PRIVATE cxx_std_20)
    target_link_libraries(${embedding_join_target} PRIVATE
      svp::builder svp::exec svp::models svp::package svp::vision svp::vision_tasks
      nlohmann_json::nlohmann_json)
    add_test(NAME ${embedding_join_target} COMMAND ${embedding_join_target})
  endforeach()

  add_executable(svp-builder-asr-batch-plan-tests tests/asr_batch_plan_tests.cpp)
  target_include_directories(svp-builder-asr-batch-plan-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
  target_compile_features(svp-builder-asr-batch-plan-tests PRIVATE cxx_std_20)
  target_link_libraries(svp-builder-asr-batch-plan-tests PRIVATE svp::builder svp::vision_tasks)
  add_test(NAME svp-builder-asr-batch-plan-tests COMMAND svp-builder-asr-batch-plan-tests)

  add_executable(svp-builder-speech-calibration-clip-tests
    tests/speech_calibration_clip_tests.cpp
  )
  target_include_directories(svp-builder-speech-calibration-clip-tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
  )
  target_compile_features(svp-builder-speech-calibration-clip-tests PRIVATE cxx_std_20)
  target_link_libraries(svp-builder-speech-calibration-clip-tests
    PRIVATE
      svp::builder
      svp::audio
      svp::audio_tasks
      svp::core
      svp::exec
      svp::models
      nlohmann_json::nlohmann_json
  )
  add_test(NAME svp-builder-speech-calibration-clip-tests
           COMMAND svp-builder-speech-calibration-clip-tests)

  add_executable(svp-builder-tracking-window-plan-tests
    tests/tracking_window_plan_tests.cpp
  )
  target_include_directories(svp-builder-tracking-window-plan-tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
  )
  target_compile_features(svp-builder-tracking-window-plan-tests PRIVATE cxx_std_20)
  target_link_libraries(svp-builder-tracking-window-plan-tests
    PRIVATE
      svp::builder
      svp::exec
      svp::vision
      svp::vision_tasks
      nlohmann_json::nlohmann_json
  )
  if(APPLE)
    # Calibration records live with the worker commands (Apple-only).
    target_sources(svp-builder-tracking-window-plan-tests PRIVATE
      src/workers/calibration_store.cpp
    )
    target_link_libraries(svp-builder-tracking-window-plan-tests PRIVATE svp::exec_worker)
  endif()
  add_test(NAME svp-builder-tracking-window-plan-tests
           COMMAND svp-builder-tracking-window-plan-tests)

  # When the OCR stage splits into frame batches (engine/ocr_frame_batch_plan).
  add_executable(svp-builder-ocr-work-plan-tests tests/ocr_work_plan_tests.cpp)
  target_include_directories(svp-builder-ocr-work-plan-tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${CMAKE_CURRENT_SOURCE_DIR}/tests
  )
  target_compile_features(svp-builder-ocr-work-plan-tests PRIVATE cxx_std_20)
  target_link_libraries(svp-builder-ocr-work-plan-tests
    PRIVATE
      svp::builder
      svp::models
      nlohmann_json::nlohmann_json
  )
  add_test(NAME svp-builder-ocr-work-plan-tests COMMAND svp-builder-ocr-work-plan-tests)

  # The package embedding join: coverage categories, record, gaps, sources.
  add_executable(svp-builder-embedding-join-tests
    tests/embedding_join_tests.cpp
    tests/fake_embedding_generator.cpp
  )
  target_include_directories(svp-builder-embedding-join-tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${CMAKE_CURRENT_SOURCE_DIR}/tests
  )
  target_compile_features(svp-builder-embedding-join-tests PRIVATE cxx_std_20)
  target_link_libraries(svp-builder-embedding-join-tests
    PRIVATE
      svp::builder
      svp::package
      nlohmann_json::nlohmann_json
  )
  add_test(NAME svp-builder-embedding-join-tests COMMAND svp-builder-embedding-join-tests)

  # One test target per Wave 2 embedding area; each area adds its tests to
  # its own file. They reach the builder, package, vision, audio and
  # validation code of their categories, the validation test packages and the
  # fake embedding producer.
  foreach(embedding_area IN ITEMS
      transcript-chunk        # A: transcript chunks
      scene                   # B: scenes and shot coverage
      entity-crop             # C: entity primary crops
      svpi-equivalence        # D: SVPI embedding checks and equivalence pairing
      speaker-voice           # E: #223 speaker voice
      complete-package)       # Every category in one package, through the join
    string(REPLACE "-" "_" embedding_area_file ${embedding_area})
    set(embedding_area_target svp-${embedding_area}-embedding-tests)
    add_executable(${embedding_area_target}
      tests/embedding_categories/${embedding_area_file}_embedding_tests.cpp
      tests/fake_embedding_generator.cpp
      ${CMAKE_SOURCE_DIR}/packages/svp-validation/tests/embedding_test_package.cpp
    )
    target_compile_features(${embedding_area_target} PRIVATE cxx_std_20)
    target_compile_options(${embedding_area_target} PRIVATE -UNDEBUG)
    target_include_directories(${embedding_area_target} PRIVATE
      ${CMAKE_CURRENT_SOURCE_DIR}/src
      ${CMAKE_CURRENT_SOURCE_DIR}/tests
      ${CMAKE_SOURCE_DIR}/packages/svp-validation/src
      ${CMAKE_SOURCE_DIR}/packages/svp-validation/tests
      ${CMAKE_SOURCE_DIR}/packages/svp-vision/src
      ${CMAKE_SOURCE_DIR}/packages/svp-audio/src
    )
    target_compile_definitions(${embedding_area_target} PRIVATE
      SVP_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
    )
    target_link_libraries(${embedding_area_target} PRIVATE
      svp::builder
      svp::audio
      svp::audio_voice_selection
      svp::blocks
      svp::exec
      svp::models
      svp::package
      svp::validation
      svp::vision
      libzip::zip
      SQLite::SQLite3
      nlohmann_json::nlohmann_json
    )
    add_test(NAME ${embedding_area_target} COMMAND ${embedding_area_target})
  endforeach()
  target_link_libraries(svp-speaker-voice-embedding-tests PRIVATE svp::vision_tasks)
  target_link_libraries(svp-complete-package-embedding-tests PRIVATE svp::vision_tasks)

  # Speaker voice (E): the producer over a controlled sherpa-onnx, packages
  # around its output, and the validator's checks of them.
  add_library(svp-speaker-voice-test-support STATIC
    tests/speaker_voice/voice_package_contents.cpp
    tests/speaker_voice/voice_package_checks.cpp
    tests/speaker_voice/voice_scenarios.cpp
    tests/speaker_voice/voice_sidecar.cpp
    tests/speaker_voice/voice_staging.cpp
    ${CMAKE_SOURCE_DIR}/packages/svp-audio/tests/controlled_sherpa.cpp
    ${CMAKE_SOURCE_DIR}/packages/svp-validation/tests/embedding_test_package.cpp
  )
  target_compile_features(svp-speaker-voice-test-support PUBLIC cxx_std_20)
  target_include_directories(svp-speaker-voice-test-support PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/tests
    ${CMAKE_SOURCE_DIR}/packages/svp-audio/src
    ${CMAKE_SOURCE_DIR}/packages/svp-audio/tests
    ${CMAKE_SOURCE_DIR}/packages/svp-validation/src
    ${CMAKE_SOURCE_DIR}/packages/svp-validation/tests
  )
  target_compile_definitions(svp-speaker-voice-test-support PRIVATE
    SVP_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
  )
  target_link_libraries(svp-speaker-voice-test-support PUBLIC
    svp::audio
    svp::audio_voice_selection
    svp::blocks
    svp::models
    svp::package
    svp::validation
    svp::vision
    SQLite::SQLite3
    nlohmann_json::nlohmann_json
  )
  foreach(voice_sample_target svp-speaker-voice-embedding-tests
                              svp-svpi-equivalence-embedding-tests
                              svp-complete-package-embedding-tests)
    target_link_libraries(${voice_sample_target} PRIVATE svp-speaker-voice-test-support)
  endforeach()
  # Decodes a generated clip; skips without ffmpeg (tests/real_media_fixture.hpp).
  set_tests_properties(svp-complete-package-embedding-tests PROPERTIES
    SKIP_REGULAR_EXPRESSION "^Skipping:")
  foreach(voice_test diarization_failure producer replay source transcribe_stage validation)
    string(REPLACE "_" "-" voice_test_name ${voice_test})
    set(voice_test_target svp-speaker-voice-${voice_test_name}-tests)
    add_executable(${voice_test_target} tests/speaker_voice/voice_${voice_test}_tests.cpp)
    target_link_libraries(${voice_test_target} PRIVATE svp-speaker-voice-test-support)
    add_test(NAME ${voice_test_target} COMMAND ${voice_test_target})
  endforeach()
  foreach(voice_task_test diarization-failure producer transcribe-stage)
    target_include_directories(svp-speaker-voice-${voice_task_test}-tests PRIVATE
      ${CMAKE_SOURCE_DIR}/packages/svp-audio/tasks/tests
    )
    target_link_libraries(svp-speaker-voice-${voice_task_test}-tests PRIVATE svp::audio_tasks)
  endforeach()
  target_include_directories(svp-speaker-voice-transcribe-stage-tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
  )
  target_link_libraries(svp-speaker-voice-transcribe-stage-tests PRIVATE svp::builder)

  add_executable(svp-builder-staging-scope-tests tests/staging_scope_tests.cpp)
  target_include_directories(svp-builder-staging-scope-tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
  )
  target_compile_features(svp-builder-staging-scope-tests PRIVATE cxx_std_20)
  target_link_libraries(svp-builder-staging-scope-tests PRIVATE svp::builder)
  add_test(NAME svp-builder-staging-scope-tests COMMAND svp-builder-staging-scope-tests)

  add_executable(svp-builder-task-engine-tests
    tests/build_task_engine_tests.cpp
  )
  target_include_directories(svp-builder-task-engine-tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
  )
  target_compile_features(svp-builder-task-engine-tests PRIVATE cxx_std_20)
  target_link_libraries(svp-builder-task-engine-tests
    PRIVATE
      svp::builder
      svp::exec
      svp::package
      svp::vision
      svp::vision_tasks
      nlohmann_json::nlohmann_json
  )

  add_executable(svp-builder-processor-provenance-tests
    tests/processor_provenance_tests.cpp
  )
  target_include_directories(svp-builder-processor-provenance-tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
  )
  target_compile_features(svp-builder-processor-provenance-tests PRIVATE cxx_std_20)
  target_link_libraries(svp-builder-processor-provenance-tests
    PRIVATE
      svp::builder
      nlohmann_json::nlohmann_json
  )

  add_executable(svp-builder-model-cache-preflight-tests
    tests/model_cache_preflight_tests.cpp
  )

  add_executable(svp-builder-progress-renderer-tests
    tests/progress_renderer_tests.cpp
  )

  add_executable(svp-builder-output-path-tests
    tests/output_path_tests.cpp
    tests/fake_embedding_generator.cpp
  )

  add_executable(svp-builder-progress-timeline-tests
    tests/progress_timeline_tests.cpp
  )

  add_executable(svp-builder-run-report-tests
    tests/build_run_report_tests.cpp
  )

  add_executable(svp-builder-thread-plan-tests
    tests/build_thread_plan_tests.cpp
  )

  add_executable(svp-builder-cli-elapsed-tests
    tests/cli_elapsed_tests.cpp
    src/cli/cli_completion.cpp
    src/cli/cli_elapsed.cpp
  )

  add_executable(svp-transport-output-policy-tests
    tests/transport_output_policy_tests.cpp
  )

  add_executable(svp-builder-runtime-tools-tests
    tests/runtime_tools_tests.cpp
  )
  target_include_directories(svp-builder-runtime-tools-tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
  )
  target_compile_features(svp-builder-runtime-tools-tests PRIVATE cxx_std_20)
  target_link_libraries(svp-builder-runtime-tools-tests
    PRIVATE
      svp::builder
      svp::audio
      svp::exec
      nlohmann_json::nlohmann_json
  )

  add_executable(svp-interlace-tests
    tests/interlace_tests.cpp
  )

  add_executable(svp-builder-output-format-tests
    tests/output_format_build_tests.cpp
  )
  target_include_directories(svp-builder-output-format-tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
  )
  target_compile_features(svp-builder-output-format-tests PRIVATE cxx_std_20)
  target_compile_options(svp-builder-output-format-tests PRIVATE -UNDEBUG)
  target_link_libraries(svp-builder-output-format-tests
    PRIVATE
      svp::builder
      svp::exec
      svp::models
      svp::package
      svp::validation
  )

  add_executable(svp-interlace-batch-tests
    tests/interlace_batch_tests.cpp
  )

  target_include_directories(svp-builder-pipeline-tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
  )
  target_compile_features(svp-builder-pipeline-tests PRIVATE cxx_std_20)
  target_compile_options(svp-builder-pipeline-tests PRIVATE -UNDEBUG)
  target_include_directories(svp-builder-pipeline-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests)
  target_compile_features(svp-builder-model-cache-preflight-tests PRIVATE cxx_std_20)
  target_compile_options(svp-builder-model-cache-preflight-tests PRIVATE -UNDEBUG)
  target_compile_features(svp-builder-progress-renderer-tests PRIVATE cxx_std_20)
  target_compile_options(svp-builder-progress-renderer-tests PRIVATE -UNDEBUG)
  target_compile_features(svp-builder-progress-timeline-tests PRIVATE cxx_std_20)
  target_compile_options(svp-builder-progress-timeline-tests PRIVATE -UNDEBUG)
  target_compile_features(svp-builder-run-report-tests PRIVATE cxx_std_20)
  target_compile_options(svp-builder-run-report-tests PRIVATE -UNDEBUG)
  target_compile_features(svp-builder-thread-plan-tests PRIVATE cxx_std_20)
  target_compile_options(svp-builder-thread-plan-tests PRIVATE -UNDEBUG)
  target_compile_features(svp-builder-cli-elapsed-tests PRIVATE cxx_std_20)
  target_compile_options(svp-builder-cli-elapsed-tests PRIVATE -UNDEBUG)
  target_compile_features(svp-transport-output-policy-tests PRIVATE cxx_std_20)
  target_compile_options(svp-transport-output-policy-tests PRIVATE -UNDEBUG)
  target_compile_features(svp-interlace-tests PRIVATE cxx_std_20)
  target_compile_features(svp-interlace-batch-tests PRIVATE cxx_std_20)

  target_link_libraries(svp-builder-reference-model-ids-tests
    PRIVATE
      svp::audio
      svp::models
      svp::vision
  )

  target_link_libraries(svp-builder-pipeline-tests
    PRIVATE
      svp::builder
      svp::models
      svp::validation
  )

  target_link_libraries(svp-builder-model-cache-preflight-tests
    PRIVATE
      svp::builder
      svp::models
      svp::package
      svp::validation
  )

  target_link_libraries(svp-builder-progress-renderer-tests
    PRIVATE
      svp::builder
  )

  target_compile_features(svp-builder-output-path-tests PRIVATE cxx_std_20)
  target_compile_options(svp-builder-output-path-tests PRIVATE -UNDEBUG)
  target_include_directories(svp-builder-output-path-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/tests)
  target_link_libraries(svp-builder-output-path-tests
    PRIVATE
      svp::builder
      svp::models
      svp::package
      svp::validation
  )

  target_link_libraries(svp-builder-progress-timeline-tests
    PRIVATE
      svp::builder
      nlohmann_json::nlohmann_json
  )

  target_link_libraries(svp-builder-run-report-tests
    PRIVATE
      svp::builder
      nlohmann_json::nlohmann_json
  )

  target_link_libraries(svp-builder-thread-plan-tests
    PRIVATE
      svp::builder
      nlohmann_json::nlohmann_json
  )

  target_include_directories(svp-builder-cli-elapsed-tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
  )

  target_link_libraries(svp-interlace-tests
    PRIVATE
      svp::builder
      svp::models
      svp::package
      svp::validation
      libzip::zip
  )

  target_include_directories(svp-transport-output-policy-tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
  )
  target_link_libraries(svp-transport-output-policy-tests PRIVATE
    svp::builder
    svp::package
  )

  target_link_libraries(svp-interlace-batch-tests
    PRIVATE
      svp::builder
      svp::package
      svp::validation
      svp::query
      libzip::zip
  )

  add_test(NAME svp-builder-reference-model-ids-tests
           COMMAND svp-builder-reference-model-ids-tests
                   ${CMAKE_SOURCE_DIR}/spec/registries/reference-model-set.json)
  add_test(NAME svp-builder-frame-plan-tests
           COMMAND svp-builder-frame-plan-tests)
  add_test(NAME svp-builder-task-engine-tests
           COMMAND svp-builder-task-engine-tests)
  add_test(NAME svp-builder-processor-provenance-tests
           COMMAND svp-builder-processor-provenance-tests)
  add_test(NAME svp-builder-pipeline-tests COMMAND svp-builder-pipeline-tests
           WORKING_DIRECTORY ${SVP_BUILDER_RUNTIME_RESOURCE_TEST_CWD})
  # The checks that decode video, as a test of their own: skips without ffmpeg
  # and ffprobe (tests/real_media_fixture.hpp).
  add_test(NAME svp-builder-pipeline-real-media-tests
           COMMAND svp-builder-pipeline-tests --real-media
           WORKING_DIRECTORY ${SVP_BUILDER_RUNTIME_RESOURCE_TEST_CWD})
  set_tests_properties(svp-builder-pipeline-real-media-tests PROPERTIES
    SKIP_REGULAR_EXPRESSION "^Skipping:")
  add_test(NAME svp-builder-model-cache-preflight-tests
           COMMAND svp-builder-model-cache-preflight-tests)
  add_test(NAME svp-builder-help-without-model-cache COMMAND svp-builder --help)
  add_test(NAME svp-builder-version-without-model-cache COMMAND svp-builder --version)
  add_test(NAME svp-builder-probe-help-without-model-cache
           COMMAND svp-builder probe --help)
  if(APPLE)
    add_executable(svp-builder-stream-deadline-tests
      tests/stream_deadline_tests.cpp
    )
    target_include_directories(svp-builder-stream-deadline-tests PRIVATE
      ${CMAKE_CURRENT_SOURCE_DIR}/src
    )
    target_compile_features(svp-builder-stream-deadline-tests PRIVATE cxx_std_20)
    target_compile_options(svp-builder-stream-deadline-tests PRIVATE -UNDEBUG)
    target_link_libraries(svp-builder-stream-deadline-tests PRIVATE svp::exec_remote)
    add_test(NAME svp-builder-stream-deadline-tests
             COMMAND svp-builder-stream-deadline-tests)

    # The worker_supply progress stage (workers/supply_progress.hpp).
    add_executable(svp-builder-supply-progress-tests
      tests/supply_progress_tests.cpp
      src/workers/supply_progress.cpp
    )
    target_include_directories(svp-builder-supply-progress-tests PRIVATE
      ${CMAKE_CURRENT_SOURCE_DIR}/src
    )
    target_compile_features(svp-builder-supply-progress-tests PRIVATE cxx_std_20)
    target_link_libraries(svp-builder-supply-progress-tests
      PRIVATE svp::builder svp::exec svp::exec_worker svp::exec_remote)
    add_test(NAME svp-builder-supply-progress-tests
             COMMAND svp-builder-supply-progress-tests)

    # Calibration scratch folders and the exit cleanup registry
    # (workers/capacity_record_support.hpp, svp/exec/exit_cleanup.hpp).
    add_executable(svp-builder-calibration-scratch-tests
      tests/calibration_scratch_tests.cpp
      src/workers/capacity_record_support.cpp
      src/workers/calibration_store.cpp
    )
    target_include_directories(svp-builder-calibration-scratch-tests PRIVATE
      ${CMAKE_CURRENT_SOURCE_DIR}/src
    )
    target_compile_features(svp-builder-calibration-scratch-tests PRIVATE cxx_std_20)
    target_link_libraries(svp-builder-calibration-scratch-tests
      PRIVATE svp::builder svp::exec svp::exec_worker svp::exec_remote svp::vision_tasks)
    add_test(NAME svp-builder-calibration-scratch-tests
             COMMAND svp-builder-calibration-scratch-tests)

    # The worker_calibration progress stage (workers/calibration_progress.hpp).
    add_executable(svp-builder-calibration-progress-tests
      tests/calibration_progress_tests.cpp
      src/workers/calibration_progress.cpp
    )
    target_include_directories(svp-builder-calibration-progress-tests PRIVATE
      ${CMAKE_CURRENT_SOURCE_DIR}/src
    )
    target_compile_features(svp-builder-calibration-progress-tests PRIVATE cxx_std_20)
    target_link_libraries(svp-builder-calibration-progress-tests PRIVATE svp::builder)
    add_test(NAME svp-builder-calibration-progress-tests
             COMMAND svp-builder-calibration-progress-tests)

    # The source relay (workers/source_relay.hpp): members supplying their
    # workers on their own threads, against worker sessions in this process.
    add_executable(svp-builder-source-relay-tests
      tests/source_relay_tests.cpp
      src/workers/source_relay.cpp
    )
    target_include_directories(svp-builder-source-relay-tests PRIVATE
      ${CMAKE_CURRENT_SOURCE_DIR}/src
      ${CMAKE_SOURCE_DIR}/packages/svp-exec/tests
      ${CMAKE_SOURCE_DIR}/packages/svp-exec/worker/tests
    )
    target_compile_features(svp-builder-source-relay-tests PRIVATE cxx_std_20)
    target_link_libraries(svp-builder-source-relay-tests
      PRIVATE svp::exec svp::exec_worker svp::exec_remote svp::progress)
    add_test(NAME svp-builder-source-relay-tests COMMAND svp-builder-source-relay-tests)
    set_tests_properties(svp-builder-source-relay-tests PROPERTIES TIMEOUT 120)

    add_executable(svp-builder-supply-overlap-tests tests/supply_overlap_tests.cpp)
    target_include_directories(svp-builder-supply-overlap-tests PRIVATE
      ${CMAKE_CURRENT_SOURCE_DIR}/src
      ${CMAKE_SOURCE_DIR}/packages/svp-exec/tests
    )
    target_link_libraries(svp-builder-supply-overlap-tests PRIVATE
      svp::builder svp::exec svp::exec_remote svp::audio_tasks svp::vision_tasks)
    add_test(NAME svp-builder-supply-overlap-tests COMMAND svp-builder-supply-overlap-tests)

    # --max-workers (workers/worker_cap.hpp): filling up to N ready workers in
    # pairing id order, and the line saying how many were left out.
    add_executable(svp-builder-worker-cap-tests
      tests/worker_cap_tests.cpp
      src/workers/worker_cap.cpp
    )
    target_include_directories(svp-builder-worker-cap-tests PRIVATE
      ${CMAKE_CURRENT_SOURCE_DIR}/src
    )
    target_compile_features(svp-builder-worker-cap-tests PRIVATE cxx_std_20)
    target_link_libraries(svp-builder-worker-cap-tests PRIVATE svp::exec svp::exec_worker)
    add_test(NAME svp-builder-worker-cap-tests COMMAND svp-builder-worker-cap-tests)

    # The worker commands parse without a model cache, a pairing, or a
    # network; `worker verify-runtime` fails cleanly on a missing runtime.
    add_test(NAME svp-builder-workers-help COMMAND svp-builder workers pair --help)
    add_test(NAME svp-builder-worker-verify-missing-runtime
             COMMAND svp-builder worker verify-runtime --runtime-dir
                     ${CMAKE_CURRENT_BINARY_DIR}/no-such-runtime)
    set_tests_properties(svp-builder-worker-verify-missing-runtime PROPERTIES WILL_FAIL TRUE)
  endif()
  # Every command that builds a package offers --distributed,
  # --require-workers, and --max-workers (distributed_cli.hpp).
  foreach(svp_distributed_command IN ITEMS
          "build" "build-batch" "interlace;create" "interlace;create-batch")
    string(REPLACE ";" "-" svp_distributed_test_name "${svp_distributed_command}")
    add_test(NAME svp-builder-${svp_distributed_test_name}-offers-distributed
             COMMAND svp-builder ${svp_distributed_command} --help)
    set_tests_properties(svp-builder-${svp_distributed_test_name}-offers-distributed PROPERTIES
      PASS_REGULAR_EXPRESSION "--distributed.*--require-workers.*--max-workers"
      ENVIRONMENT "SVP_MODEL_CACHE_DIR=${CMAKE_CURRENT_BINARY_DIR}/missing-model-cache")
  endforeach()
  set_tests_properties(
    svp-builder-help-without-model-cache
    svp-builder-version-without-model-cache
    svp-builder-probe-help-without-model-cache
    PROPERTIES
      ENVIRONMENT
        "SVP_MODEL_CACHE_DIR=${CMAKE_CURRENT_BINARY_DIR}/missing-model-cache"
  )
  add_test(NAME svp-builder-progress-renderer-tests COMMAND svp-builder-progress-renderer-tests)
  add_test(NAME svp-builder-output-path-tests
           COMMAND svp-builder-output-path-tests $<TARGET_FILE:svp-builder-test-host>
                   $<TARGET_FILE:svp-builder-strict-test-host>
           WORKING_DIRECTORY ${SVP_BUILDER_RUNTIME_RESOURCE_TEST_CWD})
  add_test(NAME svp-builder-output-path-real-media-tests
           COMMAND svp-builder-output-path-tests $<TARGET_FILE:svp-builder-test-host>
                   $<TARGET_FILE:svp-builder-strict-test-host>
                   --real-media
           WORKING_DIRECTORY ${SVP_BUILDER_RUNTIME_RESOURCE_TEST_CWD})
  set_tests_properties(svp-builder-output-path-real-media-tests PROPERTIES
    SKIP_REGULAR_EXPRESSION "^Skipping:")
  add_test(NAME svp-builder-progress-timeline-tests
           COMMAND svp-builder-progress-timeline-tests)

  # A progress stage that never stays open (progress_stage_scope.hpp), and
  # the source_fingerprint stage built on it (source_fingerprint_progress.hpp).
  foreach(svp_progress_stage_test IN ITEMS progress_stage_scope source_fingerprint_progress)
    string(REPLACE "_" "-" svp_progress_stage_test_name "${svp_progress_stage_test}")
    add_executable(svp-builder-${svp_progress_stage_test_name}-tests
      tests/${svp_progress_stage_test}_tests.cpp
    )
    target_include_directories(svp-builder-${svp_progress_stage_test_name}-tests PRIVATE
      ${CMAKE_CURRENT_SOURCE_DIR}/src
    )
    target_compile_features(svp-builder-${svp_progress_stage_test_name}-tests PRIVATE cxx_std_20)
    target_link_libraries(svp-builder-${svp_progress_stage_test_name}-tests PRIVATE svp::builder)
    add_test(NAME svp-builder-${svp_progress_stage_test_name}-tests
             COMMAND svp-builder-${svp_progress_stage_test_name}-tests)
  endforeach()
  add_test(NAME svp-builder-run-report-tests COMMAND svp-builder-run-report-tests)
  add_test(NAME svp-builder-thread-plan-tests COMMAND svp-builder-thread-plan-tests
           WORKING_DIRECTORY ${SVP_BUILDER_RUNTIME_RESOURCE_TEST_CWD})
  add_test(NAME svp-builder-runtime-tools-tests COMMAND svp-builder-runtime-tools-tests)
  add_test(NAME svp-builder-cli-elapsed-tests COMMAND svp-builder-cli-elapsed-tests)
  add_test(NAME svp-transport-output-policy-tests
           COMMAND svp-transport-output-policy-tests)
  add_test(NAME svp-builder-output-format-tests
           COMMAND svp-builder-output-format-tests $<TARGET_FILE:svp-builder-test-host>
                   $<TARGET_FILE:svp-builder-strict-test-host>
           WORKING_DIRECTORY ${SVP_BUILDER_RUNTIME_RESOURCE_TEST_CWD})
  add_test(NAME svp-builder-output-format-real-media-tests
           COMMAND svp-builder-output-format-tests $<TARGET_FILE:svp-builder-test-host>
                   $<TARGET_FILE:svp-builder-strict-test-host>
                   --real-media
           WORKING_DIRECTORY ${SVP_BUILDER_RUNTIME_RESOURCE_TEST_CWD})
  set_tests_properties(svp-builder-output-format-real-media-tests PROPERTIES
    SKIP_REGULAR_EXPRESSION "^Skipping:")
  add_test(NAME svp-interlace-tests COMMAND svp-interlace-tests
           WORKING_DIRECTORY ${SVP_BUILDER_RUNTIME_RESOURCE_TEST_CWD})
  add_test(NAME svp-interlace-real-media-tests
           COMMAND svp-interlace-tests --real-media
           WORKING_DIRECTORY ${SVP_BUILDER_RUNTIME_RESOURCE_TEST_CWD})
  set_tests_properties(svp-interlace-real-media-tests PROPERTIES
    SKIP_REGULAR_EXPRESSION "^Skipping:")
  add_test(NAME svp-interlace-batch-tests COMMAND svp-interlace-batch-tests
           WORKING_DIRECTORY ${SVP_BUILDER_RUNTIME_RESOURCE_TEST_CWD})
endif()
