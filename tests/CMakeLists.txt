set(VD_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/..")

juce_add_console_app(vd_tests PRODUCT_NAME "vd_tests" VERSION "1.0.0")
juce_generate_juce_header(vd_tests)

target_sources(vd_tests PRIVATE
    main.cpp
    EngineTests.cpp
    "${VD_ROOT}/src/core/audio/AudioEngine.cpp"
    "${VD_ROOT}/src/core/audio/DJAudioPlayer.cpp"
    "${VD_ROOT}/src/core/analysis/BpmDetector.cpp"
    "${VD_ROOT}/src/core/analysis/BeatSyncManager.cpp"
    "${VD_ROOT}/src/core/analysis/WaveformBandAnalyzer.cpp"
    "${VD_ROOT}/src/core/control/DeckController.cpp"
    "${VD_ROOT}/src/core/control/ActionDispatcher.cpp"
    "${VD_ROOT}/src/core/control/KeyboardController.cpp"
    "${VD_ROOT}/src/core/midi/MidiMapper.cpp"
    "${VD_ROOT}/src/core/data/MidiMappings.cpp"
    "${VD_ROOT}/src/core/data/TrackDataCache.cpp"
    "${VD_ROOT}/src/core/data/SafeFileWriter.cpp"
    "${VD_ROOT}/src/core/data/BackgroundJobs.cpp"
    "${VD_ROOT}/src/core/data/FileHasher.cpp"
    "${VD_ROOT}/src/core/effects/FxFactory.cpp")

target_include_directories(vd_tests PRIVATE
    "${VD_ROOT}/src"
    "${taglib_SOURCE_DIR}"
    "${taglib_SOURCE_DIR}/taglib"
    "${taglib_SOURCE_DIR}/taglib/toolkit")

# No audio or MIDI hardware needed, so these tests also run on a CI server.
target_compile_definitions(vd_tests PRIVATE
    JUCE_ALSA=0 JUCE_JACK=0 JUCE_USE_CURL=0 JUCE_WEB_BROWSER=0 VD_HEADLESS_TESTS=1)

target_link_libraries(vd_tests PRIVATE
    juce::juce_audio_basics
    juce::juce_audio_devices
    juce::juce_audio_formats
    juce::juce_dsp
    juce::juce_events
    juce::juce_recommended_config_flags
    tag)

add_test(NAME vd_tests COMMAND vd_tests)
