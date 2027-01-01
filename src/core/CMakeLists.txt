# src/core/CMakeLists.txt

add_subdirectory(audio)
add_subdirectory(control)
add_subdirectory(data)
add_subdirectory(analysis)
add_subdirectory(effects)
add_subdirectory(midi)

set(CORE_SOURCES "${AUDIO_SOURCES};${CONTROL_SOURCES};${DATA_SOURCES};${ANALYSIS_SOURCES};${EFFECTS_SOURCES};${MIDI_SOURCES}" PARENT_SCOPE)
