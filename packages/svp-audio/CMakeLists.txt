find_package(nlohmann_json CONFIG REQUIRED)
find_package(whisper CONFIG QUIET)

# Speaker voice sample selection and voice observation evidence policy
# (RC2 Section 16.2.8). Pure and model-independent: no model loading, WAV
# access or inference, so the voice producer and the validator share one
# implementation without the validator linking the audio runtime.
add_library(svp-audio-voice-selection
  src/voice_selection/speaker_voice_selection.cpp
  src/voice_selection/voice_evidence_kind.cpp
  src/voice_selection/voice_observation_evidence.cpp
  src/voice_selection/voice_observation_id.cpp
  src/voice_selection/voice_sample_range.cpp
)

add_library(svp::audio_voice_selection ALIAS svp-audio-voice-selection)

target_include_directories(svp-audio-voice-selection
  PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_compile_features(svp-audio-voice-selection PUBLIC cxx_std_20)

target_link_libraries(svp-audio-voice-selection
  PUBLIC
    svp::core
)

# The language of a transcript without words (RC2 Section 23 rules 16 and 17).
# Header only, so the transcript writer and the validator share one rule
# without the validator linking the audio runtime.
add_library(svp-audio-transcript-language INTERFACE)
add_library(svp::audio_transcript_language ALIAS svp-audio-transcript-language)
target_include_directories(svp-audio-transcript-language
  INTERFACE
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)
target_compile_features(svp-audio-transcript-language INTERFACE cxx_std_20)

if(TARGET whisper::whisper)
  set(SVP_AUDIO_WHISPER_CPP_AVAILABLE TRUE)
  set(SVP_AUDIO_WHISPER_CPP_TARGET whisper::whisper)
elseif(TARGET whisper)
  set(SVP_AUDIO_WHISPER_CPP_AVAILABLE TRUE)
  set(SVP_AUDIO_WHISPER_CPP_TARGET whisper)
else()
  set(SVP_AUDIO_WHISPER_CPP_AVAILABLE FALSE)
endif()

add_library(svp-audio
  src/asr_chunk_context.cpp
  src/asr_chunk_planner.cpp
  src/asr_chunk_run.cpp
  src/asr_chunk_reconciliation.cpp
  src/asr_execution_boundary.cpp
  src/asr_slice_workspace.cpp
  src/audio_extraction_executor.cpp
  src/ctc_forced_aligner.cpp
  src/audio_extraction_plan.cpp
  src/audio_stage_plan.cpp
  src/diarization_boundary.cpp
  src/undecodable_audio_record.cpp
  src/loudness_meter.cpp
  src/microphone_signal.cpp
  src/microphone_transcript.cpp
  src/microphone_word_ownership.cpp
  src/phoneme_lexicon.cpp
  src/sherpa_diarization/api.cpp
  src/sherpa_diarization/asr_word_assignment.cpp
  src/sherpa_diarization/embeddings.cpp
  src/sherpa_diarization/observation_embedding.cpp
  src/sherpa_diarization/observation_fold.cpp
  src/sherpa_diarization/piece_speakers.cpp
  src/sherpa_diarization/runner.cpp
  src/sherpa_diarization/sequence_decoder.cpp
  src/sherpa_diarization/speaker_grouping.cpp
  src/sherpa_diarization/voice_clusters.cpp
  src/sherpa_diarization/wav_reader.cpp
  src/sherpa_diarization/windowing.cpp
  src/sherpa_diarization/window_map.cpp
  src/sherpa_diarization/word_assignment/delayed_segment_handoff_repair.cpp
  src/sherpa_diarization/word_assignment/dominant_speaker.cpp
  src/sherpa_diarization/word_assignment/fingerprint_update.cpp
  src/sherpa_diarization/word_assignment/group_embedding_assignment.cpp
  src/sherpa_diarization/word_assignment/group_refinement.cpp
  src/sherpa_diarization/word_assignment/interior_speaker_island_repair.cpp
  src/sherpa_diarization/word_assignment/local_refinement.cpp
  src/sherpa_diarization/word_assignment/nearest_segment_speaker.cpp
  src/sherpa_diarization/word_assignment/punctuated_segment_island_repair.cpp
  src/sherpa_diarization/word_assignment/sample_embeddings.cpp
  src/sherpa_diarization/word_assignment/segment_initialization.cpp
  src/sherpa_diarization/word_assignment/segment_overlap.cpp
  src/sherpa_diarization/word_assignment/sequence_decoder_assignments.cpp
  src/sherpa_diarization/word_assignment/speaker_fingerprints.cpp
  src/sherpa_diarization/word_assignment/speaker_ids.cpp
  src/sherpa_diarization/word_assignment/strong_segment_lock.cpp
  src/sherpa_diarization/word_assignment/undecided_voice.cpp
  src/speaker_voice/observation_evidence.cpp
  src/speaker_voice/speaker_evidence.cpp
  src/speaker_voice/staged_records.cpp
  src/speaker_voice/voice_extractor.cpp
  src/speaker_voice/voice_provenance.cpp
  src/speaker_voice/voice_sources.cpp
  src/speaker_voice_embedding.cpp
  src/speaker_voice_omission.cpp
  src/spectrum_analyzer.cpp
  src/float_pcm_decode.cpp
  src/signal_health_analyzer.cpp
  src/signal_health_records.cpp
  src/signal_health_stage.cpp
  src/signal_health/click_detector.cpp
  src/signal_health/clip_run_detector.cpp
  src/signal_health/span_statistics.cpp
  src/staged_audio_files.cpp
  src/sherpa_diarization/word_assignment/word_local_boundary_marking.cpp
  src/sherpa_diarization/word_assignment_replay.cpp
  src/sherpa_diarization/word_refinement.cpp
  src/transcript_records.cpp
  src/transcript_writer.cpp
  src/transcript_writer/speaker_assignment.cpp
  src/transcript_writer/speaker_records.cpp
  src/transcript_writer/speaker_voice_observation_records.cpp
  src/transcript_writer/status_strings.cpp
  src/transcript_writer/transcript_language.cpp
  src/transcript_writer/transcript_metadata.cpp
  src/transcript_writer/word_records.cpp
  src/vad_execution_boundary.cpp
  src/vad_task_plan.cpp
  src/waveform_envelope.cpp
  src/wav_slice.cpp
  src/whisper_model.cpp
  src/whisper_cpp_backend.cpp
  src/whisper_cpp_model.cpp
  src/whisper_pcm_reader.cpp
  src/whisper_vad_speech.cpp
  src/word_boundary_conversion.cpp
  src/wordless_speech_detection.cpp
)

add_library(svp::audio ALIAS svp-audio)

target_include_directories(svp-audio
  PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
  PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
    ${CMAKE_CURRENT_SOURCE_DIR}/third_party
)

target_compile_features(svp-audio PUBLIC cxx_std_20)

if(SVP_AUDIO_WHISPER_CPP_AVAILABLE)
  target_compile_definitions(svp-audio PUBLIC SVP_AUDIO_WHISPER_CPP_AVAILABLE=1)
  target_link_libraries(svp-audio PRIVATE ${SVP_AUDIO_WHISPER_CPP_TARGET})
endif()

target_link_libraries(svp-audio
  PUBLIC
    nlohmann_json::nlohmann_json
    svp::media
    svp::models
  PRIVATE
    svp::audio_voice_selection
    svp::exec
)

if(BUILD_TESTING)
  add_executable(svp-audio-tests
    tests/asr_boundary_tests.cpp
    tests/asr_chunk_seam_tests.cpp
    tests/asr_chunk_purity_tests.cpp
    tests/asr_slice_workspace_tests.cpp
    tests/audio_stage_tests.cpp
    tests/diarization_boundary_tests.cpp
    tests/microphone_transcript_tests.cpp
    tests/punctuated_segment_island_tests.cpp
    tests/audio_transcript_tests.cpp
    tests/real_diarization_fixture_tests.cpp
    tests/sequence_decoder_assignment_tests.cpp
    tests/spectrum_analyzer_tests.cpp
    tests/strong_segment_lock_tests.cpp
    tests/transcript_record_tests.cpp
    tests/undecodable_audio_plan_tests.cpp
    tests/transcript_speaker_summary_tests.cpp
    tests/transcript_word_assignment_tests.cpp
    tests/transcript_writer_artifact_tests.cpp
    tests/whisper_signal_tests.cpp
  )

  target_compile_features(svp-audio-tests PRIVATE cxx_std_20)
  target_compile_options(svp-audio-tests PRIVATE -UNDEBUG)

  target_compile_definitions(svp-audio-tests
    PRIVATE
      SVP_REPO_ROOT="${CMAKE_SOURCE_DIR}"
  )

  target_link_libraries(svp-audio-tests
    PRIVATE
      svp::audio
  )

  add_test(NAME svp-audio-tests COMMAND svp-audio-tests)

  add_executable(svp-audio-signal-health-tests tests/signal_health_analyzer_tests.cpp)
  target_compile_features(svp-audio-signal-health-tests PRIVATE cxx_std_20)
  target_compile_options(svp-audio-signal-health-tests PRIVATE -UNDEBUG)
  target_compile_definitions(svp-audio-signal-health-tests
    PRIVATE
      SVP_REPO_ROOT="${CMAKE_SOURCE_DIR}"
  )
  target_link_libraries(svp-audio-signal-health-tests PRIVATE svp::audio)
  add_test(NAME svp-audio-signal-health-tests COMMAND svp-audio-signal-health-tests)

  add_executable(svp-audio-wordless-transcript-tests tests/wordless_transcript_tests.cpp)
  target_compile_features(svp-audio-wordless-transcript-tests PRIVATE cxx_std_20)
  target_compile_options(svp-audio-wordless-transcript-tests PRIVATE -UNDEBUG)
  target_compile_definitions(svp-audio-wordless-transcript-tests
    PRIVATE
      SVP_REPO_ROOT="${CMAKE_SOURCE_DIR}"
  )
  target_link_libraries(svp-audio-wordless-transcript-tests PRIVATE svp::audio)
  add_test(NAME svp-audio-wordless-transcript-tests
    COMMAND svp-audio-wordless-transcript-tests)

  add_executable(svp-audio-voice-selection-tests tests/voice_selection_tests.cpp)
  target_compile_features(svp-audio-voice-selection-tests PRIVATE cxx_std_20)
  target_compile_options(svp-audio-voice-selection-tests PRIVATE -UNDEBUG)
  target_link_libraries(svp-audio-voice-selection-tests PRIVATE svp::audio_voice_selection)
  add_test(NAME svp-audio-voice-selection-tests COMMAND svp-audio-voice-selection-tests)

  add_executable(svp-audio-observation-embedding-tests
    tests/observation_embedding_tests.cpp
    tests/controlled_sherpa.cpp
  )
  target_compile_features(svp-audio-observation-embedding-tests PRIVATE cxx_std_20)
  target_compile_options(svp-audio-observation-embedding-tests PRIVATE -UNDEBUG)
  target_include_directories(svp-audio-observation-embedding-tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
  )
  target_link_libraries(svp-audio-observation-embedding-tests PRIVATE svp::audio)
  add_test(NAME svp-audio-observation-embedding-tests
    COMMAND svp-audio-observation-embedding-tests)

  add_executable(svp-audio-speaker-grouping-tests tests/speaker_grouping_tests.cpp)
  target_compile_features(svp-audio-speaker-grouping-tests PRIVATE cxx_std_20)
  target_compile_options(svp-audio-speaker-grouping-tests PRIVATE -UNDEBUG)
  target_include_directories(svp-audio-speaker-grouping-tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
  )
  target_link_libraries(svp-audio-speaker-grouping-tests PRIVATE svp::audio)
  add_test(NAME svp-audio-speaker-grouping-tests COMMAND svp-audio-speaker-grouping-tests)

  add_executable(svp-audio-diarization-speakers-tests
    tests/diarization_speakers_tests.cpp
    tests/controlled_sherpa.cpp
  )
  target_compile_features(svp-audio-diarization-speakers-tests PRIVATE cxx_std_20)
  target_compile_options(svp-audio-diarization-speakers-tests PRIVATE -UNDEBUG)
  target_include_directories(svp-audio-diarization-speakers-tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
  )
  target_link_libraries(svp-audio-diarization-speakers-tests PRIVATE svp::audio)
  add_test(NAME svp-audio-diarization-speakers-tests
    COMMAND svp-audio-diarization-speakers-tests)

  add_executable(svp-audio-undecided-voice-tests
    tests/undecided_voice_tests.cpp
    tests/controlled_sherpa.cpp
  )
  target_compile_features(svp-audio-undecided-voice-tests PRIVATE cxx_std_20)
  target_compile_options(svp-audio-undecided-voice-tests PRIVATE -UNDEBUG)
  target_include_directories(svp-audio-undecided-voice-tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
  )
  target_link_libraries(svp-audio-undecided-voice-tests PRIVATE svp::audio)
  add_test(NAME svp-audio-undecided-voice-tests COMMAND svp-audio-undecided-voice-tests)

  add_executable(svp-audio-kept-segment-speaker-tests
    tests/kept_segment_speaker_tests.cpp
    tests/controlled_sherpa.cpp
  )
  target_compile_features(svp-audio-kept-segment-speaker-tests PRIVATE cxx_std_20)
  target_compile_options(svp-audio-kept-segment-speaker-tests PRIVATE -UNDEBUG)
  target_include_directories(svp-audio-kept-segment-speaker-tests PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
  )
  target_link_libraries(svp-audio-kept-segment-speaker-tests PRIVATE svp::audio)
  add_test(NAME svp-audio-kept-segment-speaker-tests
    COMMAND svp-audio-kept-segment-speaker-tests)

  # Exits with a whisper.cpp model still cached; passes only if process
  # teardown is clean (see the file header).
  add_executable(svp-audio-exit-teardown-test tests/whisper_exit_teardown_main.cpp)
  target_compile_features(svp-audio-exit-teardown-test PRIVATE cxx_std_20)
  target_compile_definitions(svp-audio-exit-teardown-test
    PRIVATE
      SVP_REPO_ROOT="${CMAKE_SOURCE_DIR}"
  )
  target_link_libraries(svp-audio-exit-teardown-test PRIVATE svp::audio)
  add_test(NAME svp-audio-exit-teardown-test COMMAND svp-audio-exit-teardown-test)
endif()

add_subdirectory(tasks)
