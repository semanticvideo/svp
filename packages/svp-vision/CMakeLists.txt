find_package(nlohmann_json CONFIG REQUIRED)
find_package(OpenCV REQUIRED COMPONENTS core imgproc video calib3d)

add_library(svp-vision
  src/canonical_frame_input.cpp
  src/color_frame_sampling.cpp
  src/dense_scan/black_picture.cpp
  src/dense_scan/dense_frame_scan.cpp
  src/dense_scan/frame_signals.cpp
  src/dense_scan/scan_coverage.cpp
  src/every_frame_analysis.cpp
  src/face_capture/best_snapshots.cpp
  src/face_capture/face_appearance_builder.cpp
  src/face_capture/face_capture_parameters.cpp
  src/face_capture/face_capture_policy.cpp
  src/face_capture/face_finder.cpp
  src/face_capture/face_frame_analysis.cpp
  src/face_capture/face_geometry.cpp
  src/face_capture/face_linking.cpp
  src/face_capture/face_matcher.cpp
  src/face_capture/face_models.cpp
  src/face_capture/face_record_names.cpp
  src/face_capture/face_sample_check.cpp
  src/face_capture/face_sampling.cpp
  src/face_capture/face_selection.cpp
  src/face_capture/face_snapshot_encoder.cpp
  src/face_capture/face_window_capture.cpp
  src/face_capture/jpeg_stream.cpp
  src/face_capture/sample_coverage.cpp
  src/face_capture/snapshot_cut.cpp
  src/face_capture/yunet_decoder.cpp
  src/frame_catalog.cpp
  src/frame_plan.cpp
  src/color_observation_records.cpp
  src/color_quantization.cpp
  src/source_frame_id.cpp
  src/source_frames_output.cpp
  src/depth_generation.cpp
  src/embedding_generation.cpp
  src/embedding_generation/shot_keyframe_embedding.cpp
  src/embedding_generation/scene_text_input.cpp
  src/embedding_generation/scene_visual_embedding.cpp
  src/embedding_generation/entity_crop_input.cpp
  src/embedding_generation/entity_crop_frame_source.cpp
  src/embedding_generation/entity_crop_cut.cpp
  src/embedding_generation/entity_crop_decode_groups.cpp
  src/embedding_generation/entity_crop_embedding_work.cpp
  src/embedding_generation/entity_crop_batch.cpp
  src/embedding_generation/entity_crop_lanes.cpp
  src/evidence_crop.cpp
  src/evidence_crop_batch.cpp
  src/evidence_crop_work.cpp
  src/keyframe_embedding_work.cpp
  src/text_embedding_work.cpp
  src/foundation_color_observations.cpp
  src/foundation_color_staging.cpp
  src/foundation_ocr_staging.cpp
  src/observation_pipeline_plan.cpp
  src/ocr_batch_policy.cpp
  src/ocr_frame_batch.cpp
  src/ocr_frame_batch_reduction.cpp
  src/ocr_frame_detections_codec.cpp
  src/ocr_generation/common.cpp
  src/ocr_generation/crop_hardening.cpp
  src/ocr_generation/numeric_parser.cpp
  src/ocr_generation/pp_ocr_options.cpp
  src/ocr_generation/reconciliation.cpp
  src/ocr_generation/record_emission.cpp
  src/ocr_generation/result_json.cpp
  src/ocr_generation/sample_collection.cpp
  src/ocr_generation/stage_completion.cpp
  src/ocr_generation/staging_io.cpp
  src/ocr_generation.cpp
  src/ocr_recognition_reuse.cpp
  src/ocr_sample_plan.cpp
  src/ocr_temporal_sampling.cpp
  src/parallel_group_memory.cpp
  src/multi_output_command.cpp
  src/piped_process.cpp
  src/camera_shake/camera_path.cpp
  src/camera_shake/camera_shake_analysis.cpp
  src/camera_shake/camera_shake_policy.cpp
  src/camera_shake/camera_shake_records.cpp
  src/camera_shake/frame_motion.cpp
  src/camera_shake/jitter_frequency.cpp
  src/camera_shake/motion_batches.cpp
  src/camera_shake/rising_frames.cpp
  src/camera_shake/shake_spans.cpp
  src/camera_shake/shot_camera_motion.cpp
  src/picture_health/flash_transitions.cpp
  src/picture_health/held_picture.cpp
  src/picture_health/picture_health_analysis.cpp
  src/picture_health/picture_health_policy.cpp
  src/picture_health/picture_health_records.cpp
  src/picture_health/picture_spans.cpp
  src/picture_health/visual_field.cpp
  src/pp_ocr/detection.cpp
  src/pp_ocr/model_bundles.cpp
  src/pp_ocr/recognition.cpp
  src/pp_ocr.cpp
  src/real_frame_color_sampling.cpp
  src/scene_segmentation.cpp
  src/shot_detection/blend_windows.cpp
  src/shot_detection/change_runs.cpp
  src/shot_detection/dark_transitions.cpp
  src/shot_detection/detected_shots.cpp
  src/shot_detection/frame_comparison.cpp
  src/shot_detection/scan_history.cpp
  src/shot_detection/short_dark_runs.cpp
  src/shot_detection/shot_boundaries.cpp
  src/shot_detection/shot_boundary_detector.cpp
  src/shot_detection/shot_detection_policy.cpp
  src/shot_detection/shot_detection_result.cpp
  src/shot_detection/shot_frames.cpp
  src/shot_detection/shot_scenes.cpp
  src/shot_detection/timeline_color_input.cpp
  src/shot_detection/transition.cpp
  src/bert_text_normalizer.cpp
  src/text_normalization_tables.cpp
  src/text_tokenizer.cpp
  src/utf8_code_points.cpp
  src/visual_entity_pipeline.cpp
  src/visual_entity_depth_proposals.cpp
  src/visual_entity_depth_schedule.cpp
  src/visual_entity_cut_detection.cpp
  src/visual_entity_frame_decoder.cpp
  src/visual_entity_grabcut.cpp
  src/visual_entity_detector.cpp
  src/visual_entity_identity_reconciliation.cpp
  src/visual_entity_motion_policy.cpp
  src/visual_entity_sampling.cpp
  src/visual_entity_tracker.cpp
  src/visual_entity_window.cpp
  src/visual_entity_window_assembler.cpp
  src/visual_entity_window_codec.cpp
  src/visual_entity_window_fold.cpp
  src/visual_entity_window_ownership.cpp
  src/visual_entity_window_reduction.cpp
  src/vision_embedding_input.cpp
  src/mask_writer.cpp
  src/mask_stream_writer.cpp
  src/noise_suppression.cpp
)

add_library(svp::vision ALIAS svp-vision)

target_include_directories(svp-vision
  PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_compile_features(svp-vision PUBLIC cxx_std_20)

target_link_libraries(svp-vision
  PUBLIC
    nlohmann_json::nlohmann_json
    svp::blocks
    svp::media
    svp::models
  PRIVATE
    svp::progress
    opencv_core
    opencv_imgproc
    # vcpkg's opencv_video target pulls opencv_dnn into this static binary,
    # which conflicts with ONNX Runtime's schema registry during OCR model load.
    $<TARGET_FILE:opencv_video>
    opencv_calib3d
)

add_executable(svp-visual-entity-diagnostic
  tools/visual_entity_diagnostic.cpp
)

add_executable(svp-visual-entity-fixture-score
  tools/visual_entity_fixture_score.cpp
)

add_executable(svp-visual-entity-detector-diagnostic
  tools/visual_entity_detector_diagnostic.cpp
)

target_compile_features(svp-visual-entity-detector-diagnostic PRIVATE cxx_std_20)

target_link_libraries(svp-visual-entity-detector-diagnostic
  PRIVATE
    svp::vision
)

target_compile_features(svp-visual-entity-fixture-score PRIVATE cxx_std_20)

target_link_libraries(svp-visual-entity-fixture-score
  PRIVATE
    nlohmann_json::nlohmann_json
)

target_compile_features(svp-visual-entity-diagnostic PRIVATE cxx_std_20)

target_link_libraries(svp-visual-entity-diagnostic
  PRIVATE
    svp::vision
)

if(BUILD_TESTING)
  add_executable(svp-vision-frame-plan-tests
    tests/frame_plan_tests.cpp
  )

  target_compile_features(svp-vision-frame-plan-tests PRIVATE cxx_std_20)

  target_link_libraries(svp-vision-frame-plan-tests
    PRIVATE
      svp::vision
  )

  add_test(NAME svp-vision-frame-plan-tests
           COMMAND svp-vision-frame-plan-tests)

  add_executable(svp-vision-visual-entity-sampling-tests
    tests/visual_entity_sampling_tests.cpp
  )

  target_compile_features(svp-vision-visual-entity-sampling-tests PRIVATE
    cxx_std_20
  )

  target_link_libraries(svp-vision-visual-entity-sampling-tests
    PRIVATE
      svp::vision
  )

  add_test(NAME svp-vision-visual-entity-sampling-tests
           COMMAND svp-vision-visual-entity-sampling-tests)

  # What the builder and the validator share about faces: sampling, boxes,
  # names and the recorded parameters.
  add_executable(svp-vision-face-contract-tests
    tests/face_capture/face_contract_tests.cpp
  )
  target_compile_features(svp-vision-face-contract-tests PRIVATE cxx_std_20)
  target_link_libraries(svp-vision-face-contract-tests PRIVATE svp::vision)
  add_test(NAME svp-vision-face-contract-tests COMMAND svp-vision-face-contract-tests)

  # Finding faces: the detector's answer, what the policy keeps, and the
  # pixels cut out of a frame. Then their pictures: the encoder's output taken
  # apart, and the encoder itself. Then the appearances they form.
  foreach(face_test yunet-decoder face-selection face-pixels face-frame-analysis
                    jpeg-stream face-snapshot-encoder face-appearance-builder)
    string(REPLACE "-" "_" face_test_source ${face_test})
    add_executable(svp-vision-${face_test}-tests
      tests/face_capture/${face_test_source}_tests.cpp
    )
    target_compile_features(svp-vision-${face_test}-tests PRIVATE cxx_std_20)
    target_include_directories(svp-vision-${face_test}-tests PRIVATE
      ${CMAKE_CURRENT_SOURCE_DIR}/src
    )
    target_link_libraries(svp-vision-${face_test}-tests PRIVATE
      svp::vision
      opencv_core
      opencv_imgproc
    )
    add_test(NAME svp-vision-${face_test}-tests COMMAND svp-vision-${face_test}-tests)
  endforeach()
  # The first needs the two face models in SVP_MODEL_CACHE_ROOT, the second
  # an ffmpeg.
  set_tests_properties(svp-vision-face-frame-analysis-tests
                       svp-vision-face-snapshot-encoder-tests PROPERTIES
    SKIP_REGULAR_EXPRESSION "^Skipping:")

  add_executable(svp-vision-picture-health-tests tests/picture_health_tests.cpp)
  target_compile_features(svp-vision-picture-health-tests PRIVATE cxx_std_20)
  target_link_libraries(svp-vision-picture-health-tests PRIVATE svp::vision)
  add_test(NAME svp-vision-picture-health-tests COMMAND svp-vision-picture-health-tests)

  add_executable(svp-vision-camera-shake-tests tests/camera_shake_tests.cpp)
  target_compile_features(svp-vision-camera-shake-tests PRIVATE cxx_std_20)
  target_link_libraries(svp-vision-camera-shake-tests PRIVATE svp::vision opencv_core opencv_imgproc)
  add_test(NAME svp-vision-camera-shake-tests COMMAND svp-vision-camera-shake-tests)

  add_executable(svp-vision-shot-detection-tests tests/shot_detection_tests.cpp)
  target_compile_features(svp-vision-shot-detection-tests PRIVATE cxx_std_20)
  target_link_libraries(svp-vision-shot-detection-tests PRIVATE svp::vision)
  add_test(NAME svp-vision-shot-detection-tests COMMAND svp-vision-shot-detection-tests)

  add_executable(svp-vision-piped-process-tests tests/piped_process_tests.cpp)
  target_compile_features(svp-vision-piped-process-tests PRIVATE cxx_std_20)
  target_include_directories(svp-vision-piped-process-tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
  )
  target_link_libraries(svp-vision-piped-process-tests PRIVATE svp::vision)
  add_test(NAME svp-vision-piped-process-tests COMMAND svp-vision-piped-process-tests)

  # The source frame behind a decoded picture. The second test decodes real
  # clips and skips without ffmpeg.
  foreach(frame_time_test source-frame-id source-frame-time-decode)
    string(REPLACE "-" "_" frame_time_test_source ${frame_time_test})
    add_executable(svp-vision-${frame_time_test}-tests
      tests/${frame_time_test_source}_tests.cpp
    )
    target_compile_features(svp-vision-${frame_time_test}-tests PRIVATE cxx_std_20)
    target_include_directories(svp-vision-${frame_time_test}-tests PRIVATE
      ${CMAKE_CURRENT_SOURCE_DIR}/src
    )
    target_link_libraries(svp-vision-${frame_time_test}-tests PRIVATE svp::vision svp::media)
    add_test(NAME svp-vision-${frame_time_test}-tests COMMAND svp-vision-${frame_time_test}-tests)
  endforeach()
  target_compile_definitions(svp-vision-source-frame-time-decode-tests
    PRIVATE
      SVP_SOURCE_TIME_FIXTURE_CLIP="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/crop_pixel_equality/nonaligned_seek_long_gop.mp4"
  )
  set_tests_properties(svp-vision-source-frame-time-decode-tests PROPERTIES
    SKIP_REGULAR_EXPRESSION "^Skipping:")

  # One decode for the tracker and the faces; skips without ffmpeg.
  add_executable(svp-vision-window-face-frames-tests
    tests/face_capture/window_face_frames_tests.cpp
  )
  target_compile_features(svp-vision-window-face-frames-tests PRIVATE cxx_std_20)
  target_link_libraries(svp-vision-window-face-frames-tests PRIVATE svp::vision svp::media)
  target_compile_definitions(svp-vision-window-face-frames-tests
    PRIVATE
      SVP_FACE_FIXTURE_CLIP="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/crop_pixel_equality/nonaligned_seek_long_gop.mp4"
  )
  add_test(NAME svp-vision-window-face-frames-tests COMMAND svp-vision-window-face-frames-tests)
  set_tests_properties(svp-vision-window-face-frames-tests PROPERTIES
    SKIP_REGULAR_EXPRESSION "^Skipping:")

  add_executable(svp-vision-face-window-reduction-tests
    tests/face_capture/face_window_reduction_tests.cpp
  )
  target_compile_features(svp-vision-face-window-reduction-tests PRIVATE cxx_std_20)
  target_link_libraries(svp-vision-face-window-reduction-tests PRIVATE svp::vision)
  add_test(NAME svp-vision-face-window-reduction-tests
           COMMAND svp-vision-face-window-reduction-tests)

  add_executable(svp-vision-visual-entity-frame-decoder-tests
    tests/visual_entity_frame_decoder_tests.cpp
  )

  target_compile_features(svp-vision-visual-entity-frame-decoder-tests PRIVATE
    cxx_std_20
  )

  target_link_libraries(svp-vision-visual-entity-frame-decoder-tests PRIVATE
    svp::vision
  )

  add_test(NAME svp-vision-visual-entity-frame-decoder-tests
           COMMAND svp-vision-visual-entity-frame-decoder-tests)

  add_executable(svp-vision-visual-entity-detector-policy-tests
    tests/visual_entity_detector_policy_tests.cpp
  )

  target_compile_features(svp-vision-visual-entity-detector-policy-tests PRIVATE
    cxx_std_20
  )

  target_link_libraries(svp-vision-visual-entity-detector-policy-tests PRIVATE
    svp::vision
  )

  add_test(NAME svp-vision-visual-entity-detector-policy-tests
           COMMAND svp-vision-visual-entity-detector-policy-tests)

  add_executable(svp-vision-visual-entity-window-assembler-tests
    tests/visual_entity_window_assembler_tests.cpp
  )

  target_compile_features(svp-vision-visual-entity-window-assembler-tests
    PRIVATE
      cxx_std_20
  )

  target_link_libraries(svp-vision-visual-entity-window-assembler-tests
    PRIVATE
      svp::vision
  )

  add_test(NAME svp-vision-visual-entity-window-assembler-tests
           COMMAND svp-vision-visual-entity-window-assembler-tests)

  add_executable(svp-vision-visual-entity-depth-proposal-tests
    tests/visual_entity_depth_proposal_tests.cpp
  )

  target_compile_features(svp-vision-visual-entity-depth-proposal-tests PRIVATE
    cxx_std_20
  )

  target_link_libraries(svp-vision-visual-entity-depth-proposal-tests
    PRIVATE
      svp::vision
      opencv_core
  )

  add_test(NAME svp-vision-visual-entity-depth-proposal-tests
           COMMAND svp-vision-visual-entity-depth-proposal-tests)

  add_executable(svp-vision-visual-entity-motion-policy-tests
    tests/visual_entity_motion_policy_tests.cpp
  )

  target_compile_features(svp-vision-visual-entity-motion-policy-tests PRIVATE
    cxx_std_20
  )

  target_link_libraries(svp-vision-visual-entity-motion-policy-tests
    PRIVATE
      svp::vision
      opencv_core
  )

  add_test(NAME svp-vision-visual-entity-motion-policy-tests
           COMMAND svp-vision-visual-entity-motion-policy-tests)

  add_executable(svp-vision-visual-entity-grabcut-tests
    tests/visual_entity_grabcut_tests.cpp
  )

  target_compile_features(svp-vision-visual-entity-grabcut-tests PRIVATE
    cxx_std_20
  )

  target_link_libraries(svp-vision-visual-entity-grabcut-tests
    PRIVATE
      svp::vision
      opencv_core
      opencv_imgproc
  )

  add_test(NAME svp-vision-visual-entity-grabcut-tests
           COMMAND svp-vision-visual-entity-grabcut-tests)

  add_executable(svp-vision-visual-entity-window-tests
    tests/visual_entity_window_tests.cpp
  )

  target_compile_features(svp-vision-visual-entity-window-tests PRIVATE
    cxx_std_20
  )

  target_link_libraries(svp-vision-visual-entity-window-tests
    PRIVATE
      svp::vision
  )

  add_test(NAME svp-vision-visual-entity-window-tests
           COMMAND svp-vision-visual-entity-window-tests)
  # Window independence on a real video; skips unless the source, models,
  # and ffmpeg are named by SVP_TRACK_WINDOW_TEST_* / SVP_MODEL_CACHE_ROOT.
  add_test(NAME svp-vision-visual-entity-window-independence-tests
           COMMAND svp-vision-visual-entity-window-tests --real-video)
  set_tests_properties(svp-vision-visual-entity-window-independence-tests PROPERTIES
    SKIP_REGULAR_EXPRESSION "^Skipping:")

  add_executable(svp-vision-visual-entity-depth-schedule-tests
    tests/visual_entity_depth_schedule_tests.cpp
  )

  target_compile_features(svp-vision-visual-entity-depth-schedule-tests PRIVATE
    cxx_std_20
  )

  target_link_libraries(svp-vision-visual-entity-depth-schedule-tests
    PRIVATE
      svp::vision
  )

  add_test(NAME svp-vision-visual-entity-depth-schedule-tests
           COMMAND svp-vision-visual-entity-depth-schedule-tests)

  add_executable(svp-vision-visual-entity-cut-detection-tests
    tests/visual_entity_cut_detection_tests.cpp
  )
  target_link_libraries(svp-vision-visual-entity-cut-detection-tests
    PRIVATE svp::vision)
  add_test(NAME svp-vision-visual-entity-cut-detection-tests
           COMMAND svp-vision-visual-entity-cut-detection-tests)

  add_executable(svp-vision-plan-tests
    tests/observation_pipeline_plan_tests.cpp
  )

  target_compile_features(svp-vision-plan-tests PRIVATE cxx_std_20)

  target_link_libraries(svp-vision-plan-tests
    PRIVATE
      svp::vision
  )

  add_test(NAME svp-vision-plan-tests COMMAND svp-vision-plan-tests)

  add_executable(svp-vision-color-quantization-tests
    tests/color_quantization_tests.cpp
  )

  target_compile_features(svp-vision-color-quantization-tests PRIVATE cxx_std_20)

  target_link_libraries(svp-vision-color-quantization-tests
    PRIVATE
      svp::vision
  )

  add_test(NAME svp-vision-color-quantization-tests
           COMMAND svp-vision-color-quantization-tests)

  add_executable(svp-vision-color-observation-records-tests
    tests/color_observation_records_tests.cpp
  )

  target_compile_features(svp-vision-color-observation-records-tests PRIVATE cxx_std_20)

  target_link_libraries(svp-vision-color-observation-records-tests
    PRIVATE
      svp::vision
  )

  add_test(NAME svp-vision-color-observation-records-tests
           COMMAND svp-vision-color-observation-records-tests)

  add_executable(svp-vision-color-frame-sampling-tests
    tests/color_frame_sampling_tests.cpp
  )

  target_compile_features(svp-vision-color-frame-sampling-tests PRIVATE cxx_std_20)

  target_link_libraries(svp-vision-color-frame-sampling-tests
    PRIVATE
      svp::vision
  )

  add_test(NAME svp-vision-color-frame-sampling-tests
           COMMAND svp-vision-color-frame-sampling-tests)

  add_executable(svp-vision-foundation-color-observations-tests
    tests/foundation_color_observations_tests.cpp
  )

  target_compile_features(svp-vision-foundation-color-observations-tests
    PRIVATE
      cxx_std_20
  )

  target_link_libraries(svp-vision-foundation-color-observations-tests
    PRIVATE
      svp::vision
  )

  add_test(NAME svp-vision-foundation-color-observations-tests
           COMMAND svp-vision-foundation-color-observations-tests)

  add_executable(svp-vision-foundation-color-staging-tests
    tests/foundation_color_staging_tests.cpp
  )

  target_compile_features(svp-vision-foundation-color-staging-tests
    PRIVATE
      cxx_std_20
  )

  target_link_libraries(svp-vision-foundation-color-staging-tests
    PRIVATE
      svp::vision
  )

  target_compile_definitions(svp-vision-foundation-color-staging-tests
    PRIVATE
      SVP_COLOR_FIXTURE_CLIP="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/crop_pixel_equality/vfr_irregular_pts.mp4"
  )

  add_test(NAME svp-vision-foundation-color-staging-tests
           COMMAND svp-vision-foundation-color-staging-tests)
  # The checks that decode the fixture clip; skips without ffmpeg.
  add_test(NAME svp-vision-foundation-color-staging-real-media-tests
           COMMAND svp-vision-foundation-color-staging-tests --real-media)
  set_tests_properties(svp-vision-foundation-color-staging-real-media-tests PROPERTIES
    SKIP_REGULAR_EXPRESSION "^Skipping:")

  add_executable(svp-vision-real-frame-color-sampling-tests
    tests/real_frame_color_sampling_tests.cpp
  )

  target_compile_features(svp-vision-real-frame-color-sampling-tests
    PRIVATE
      cxx_std_20
  )

  target_link_libraries(svp-vision-real-frame-color-sampling-tests
    PRIVATE
      svp::vision
  )

  add_test(NAME svp-vision-real-frame-color-sampling-tests
           COMMAND svp-vision-real-frame-color-sampling-tests)

  add_executable(svp-vision-scene-segmentation-tests
    tests/scene_segmentation_tests.cpp
  )

  target_compile_features(svp-vision-scene-segmentation-tests PRIVATE
    cxx_std_20
  )

  target_link_libraries(svp-vision-scene-segmentation-tests
    PRIVATE
      svp::vision
  )

  add_test(NAME svp-vision-scene-segmentation-tests
           COMMAND svp-vision-scene-segmentation-tests)

  add_executable(svp-vision-foundation-ocr-staging-tests
    tests/foundation_ocr_staging_tests.cpp
  )

  target_compile_features(svp-vision-foundation-ocr-staging-tests
    PRIVATE
      cxx_std_20
  )

  target_link_libraries(svp-vision-foundation-ocr-staging-tests
    PRIVATE
      svp::vision
  )

  add_test(NAME svp-vision-foundation-ocr-staging-tests
           COMMAND svp-vision-foundation-ocr-staging-tests)

  add_executable(svp-vision-depth-generation-boundary-tests
    tests/depth_generation_boundary_tests.cpp
  )

  target_compile_features(svp-vision-depth-generation-boundary-tests PRIVATE
    cxx_std_20
  )

  target_link_libraries(svp-vision-depth-generation-boundary-tests
    PRIVATE
      svp::vision
  )

  add_test(NAME svp-vision-depth-generation-boundary-tests
           COMMAND svp-vision-depth-generation-boundary-tests)

  add_executable(svp-vision-shot-keyframe-embedding-tests
    tests/shot_keyframe_embedding_tests.cpp
  )

  target_compile_features(svp-vision-shot-keyframe-embedding-tests PRIVATE
    cxx_std_20
  )

  target_compile_options(svp-vision-shot-keyframe-embedding-tests PRIVATE -UNDEBUG)

  target_include_directories(svp-vision-shot-keyframe-embedding-tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
  )

  target_link_libraries(svp-vision-shot-keyframe-embedding-tests
    PRIVATE
      svp::vision
  )

  add_test(NAME svp-vision-shot-keyframe-embedding-tests
           COMMAND svp-vision-shot-keyframe-embedding-tests)

  add_executable(svp-vision-evidence-crop-linking-tests
    tests/evidence_crop_linking_tests.cpp
  )

  target_compile_features(svp-vision-evidence-crop-linking-tests PRIVATE
    cxx_std_20
  )

  target_link_libraries(svp-vision-evidence-crop-linking-tests
    PRIVATE
      svp::vision
  )

  add_test(NAME svp-vision-evidence-crop-linking-tests
           COMMAND svp-vision-evidence-crop-linking-tests)

  add_executable(svp-vision-ocr-temporal-sampling-tests
    tests/ocr_temporal_sampling_tests.cpp
  )

  target_compile_features(svp-vision-ocr-temporal-sampling-tests PRIVATE
    cxx_std_20
  )

  target_link_libraries(svp-vision-ocr-temporal-sampling-tests
    PRIVATE
      svp::vision
  )

  add_test(NAME svp-vision-ocr-temporal-sampling-tests
           COMMAND svp-vision-ocr-temporal-sampling-tests)

  add_executable(svp-vision-ocr-frame-batch-tests
    tests/ocr_frame_batch_tests.cpp
  )

  target_compile_features(svp-vision-ocr-frame-batch-tests PRIVATE
    cxx_std_20
  )

  target_compile_definitions(svp-vision-ocr-frame-batch-tests PRIVATE
    SVP_VISION_TEST_FIXTURES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures"
  )

  target_link_libraries(svp-vision-ocr-frame-batch-tests
    PRIVATE
      svp::vision
  )

  add_test(NAME svp-vision-ocr-frame-batch-tests
           COMMAND svp-vision-ocr-frame-batch-tests)

  add_executable(svp-vision-ocr-recognition-reuse-tests
    tests/ocr_recognition_reuse_tests.cpp
  )

  target_compile_features(svp-vision-ocr-recognition-reuse-tests PRIVATE
    cxx_std_20
  )

  target_link_libraries(svp-vision-ocr-recognition-reuse-tests
    PRIVATE
      svp::vision
  )

  add_test(NAME svp-vision-ocr-recognition-reuse-tests
           COMMAND svp-vision-ocr-recognition-reuse-tests)

  add_executable(svp-vision-ocr-reconciliation-tests
    tests/ocr_reconciliation_tests.cpp
  )

  target_compile_features(svp-vision-ocr-reconciliation-tests PRIVATE
    cxx_std_20
  )

  target_link_libraries(svp-vision-ocr-reconciliation-tests
    PRIVATE
      svp::vision
  )

  add_test(NAME svp-vision-ocr-reconciliation-tests
           COMMAND svp-vision-ocr-reconciliation-tests)

  add_executable(svp-vision-ocr-numeric-parser-tests
    tests/ocr_numeric_parser_tests.cpp
  )

  target_compile_features(svp-vision-ocr-numeric-parser-tests PRIVATE
    cxx_std_20
  )

  target_link_libraries(svp-vision-ocr-numeric-parser-tests
    PRIVATE
      svp::vision
  )

  add_test(NAME svp-vision-ocr-numeric-parser-tests
           COMMAND svp-vision-ocr-numeric-parser-tests)

  add_executable(svp-vision-visual-entity-tracker-tests
    tests/visual_entity_tracker_tests.cpp
  )

  target_compile_features(svp-vision-visual-entity-tracker-tests PRIVATE
    cxx_std_20
  )

  target_link_libraries(svp-vision-visual-entity-tracker-tests
    PRIVATE
      svp::vision
  )

  add_test(NAME svp-vision-visual-entity-tracker-tests
           COMMAND svp-vision-visual-entity-tracker-tests)

  add_executable(svp-vision-progress-callback-tests
    tests/progress_callback_tests.cpp
  )

  target_compile_features(svp-vision-progress-callback-tests PRIVATE
    cxx_std_20
  )

  target_link_libraries(svp-vision-progress-callback-tests
    PRIVATE
      svp::vision
  )

  add_test(NAME svp-vision-progress-callback-tests
           COMMAND svp-vision-progress-callback-tests)

  add_executable(svp-vision-pp-ocr-recognition-tests
    tests/pp_ocr_recognition_tests.cpp
  )

  target_compile_features(svp-vision-pp-ocr-recognition-tests PRIVATE
    cxx_std_20
  )

  target_link_libraries(svp-vision-pp-ocr-recognition-tests
    PRIVATE
      svp::vision
  )

  add_test(NAME svp-vision-pp-ocr-recognition-tests
           COMMAND svp-vision-pp-ocr-recognition-tests)

  add_executable(svp-vision-text-embedding-transform-tests
    tests/text_embedding_transform_tests.cpp
  )

  target_compile_features(svp-vision-text-embedding-transform-tests PRIVATE
    cxx_std_20
  )

  target_include_directories(svp-vision-text-embedding-transform-tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
  )

  target_link_libraries(svp-vision-text-embedding-transform-tests
    PRIVATE
      svp::vision
  )

  add_test(NAME svp-vision-text-embedding-transform-tests
           COMMAND svp-vision-text-embedding-transform-tests
                   ${CMAKE_SOURCE_DIR}/spec/registries/reference-model-set.json)

  add_executable(svp-vision-text-tokenizer-tests
    tests/text_tokenizer_tests.cpp
  )

  target_compile_features(svp-vision-text-tokenizer-tests PRIVATE
    cxx_std_20
  )

  target_include_directories(svp-vision-text-tokenizer-tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
  )

  target_link_libraries(svp-vision-text-tokenizer-tests
    PRIVATE
      svp::vision
  )

  add_test(NAME svp-vision-text-tokenizer-tests
           COMMAND svp-vision-text-tokenizer-tests
                   ${CMAKE_SOURCE_DIR}/spec/registries/reference-model-set.json)

  # Reference parity of the text contract on the Wave 0 fixture. Needs the
  # model cache; skips without the pinned text bundle. Links svp::package for
  # the stored-vector check the package writer applies.
  add_executable(svp-vision-text-embedding-parity-tests
    tests/text_embedding_parity_tests.cpp
  )

  target_compile_features(svp-vision-text-embedding-parity-tests PRIVATE
    cxx_std_20
  )

  target_link_libraries(svp-vision-text-embedding-parity-tests
    PRIVATE
      svp::vision
      svp::package
  )

  add_test(NAME svp-vision-text-embedding-parity-tests
           COMMAND svp-vision-text-embedding-parity-tests
                   ${CMAKE_CURRENT_SOURCE_DIR}/tests/fixtures/text_embedding_parity
                   ${CMAKE_SOURCE_DIR}/spec/registries/reference-model-set.json
                   ${CMAKE_SOURCE_DIR}/spec/registries/equivalence-profile.json)

  set_tests_properties(svp-vision-text-embedding-parity-tests PROPERTIES
    SKIP_REGULAR_EXPRESSION "^Skipping:")
endif()

# ocr.frame_batch registration for the task engine (links svp::exec).
add_subdirectory(tasks)
