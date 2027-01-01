# src/core/data/CMakeLists.txt

set(DATA_SOURCES
	"${CMAKE_CURRENT_SOURCE_DIR}/Library.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/TrackDataCache.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/FileHasher.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/AppSettings.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/MidiMappings.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/SafeFileWriter.cpp"
	"${CMAKE_CURRENT_SOURCE_DIR}/BackgroundJobs.cpp"
	PARENT_SCOPE
)
