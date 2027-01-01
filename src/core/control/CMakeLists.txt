# src/core/control/CMakeLists.txt

set(CONTROL_SOURCES
    "${CMAKE_CURRENT_SOURCE_DIR}/Actions.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/DeckState.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/DeckController.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/DeckController.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/ActionDispatcher.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/ActionDispatcher.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/KeyboardController.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/KeyboardController.cpp"
    PARENT_SCOPE
)
