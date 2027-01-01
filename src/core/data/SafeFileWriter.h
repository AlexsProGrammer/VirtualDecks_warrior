#pragma once

#include <JuceHeader.h>
#include <functional>

/**
 * Safe atomic file persistence helper (Plan 10, Step 2).
 *
 * Writes to a sibling temporary file, verifies every I/O step (open, write,
 * flush, status, overwrite), keeps a single `.bak` backup of the previous
 * non-empty file, and logs failures. Also notifies an optional error handler
 * at most once per session so the user sees a clear warning (e.g. disk full)
 * instead of silent data loss.
 */
namespace SafeFileWriter
{
	/// Callback invoked once on write failure with a human-readable message.
	using ErrorHandler = std::function<void(const juce::String& message)>;

	/// Register (or clear) the global write-error notification callback.
	void setErrorHandler(ErrorHandler handler);

	/// Reset the "already notified" flag (primarily for tests).
	void resetErrorNotification();

	/**
	 * Atomically write raw bytes to `target`.
	 * Returns true only if every step succeeded.
	 */
	bool writeFileSafely(const juce::File& target,
	                     const void* data,
	                     size_t numBytes,
	                     juce::String* outError = nullptr);

	/**
	 * Atomically write UTF-8 text to `target`.
	 * Returns true only if every step succeeded.
	 */
	bool writeFileSafely(const juce::File& target,
	                     const juce::String& utf8Content,
	                     juce::String* outError = nullptr);
} // namespace SafeFileWriter
