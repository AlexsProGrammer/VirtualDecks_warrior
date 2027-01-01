#include "SafeFileWriter.h"

#include <atomic>

namespace
{
	juce::CriticalSection& handlerLock()
	{
		static juce::CriticalSection lock;
		return lock;
	}

	SafeFileWriter::ErrorHandler& globalErrorHandler()
	{
		static SafeFileWriter::ErrorHandler handler;
		return handler;
	}

	std::atomic<bool> gErrorNotified { false };

	void reportError(const juce::File& target, const juce::String& detail, juce::String* outError)
	{
		const juce::String msg = "Could not save " + target.getFileName() + ": " + detail;
		DBG("SafeFileWriter: " << msg);
		if (outError != nullptr)
			*outError = msg;

		bool expected = false;
		if (gErrorNotified.compare_exchange_strong(expected, true))
		{
			SafeFileWriter::ErrorHandler handlerCopy;
			{
				juce::ScopedLock sl(handlerLock());
				handlerCopy = globalErrorHandler();
			}
			if (handlerCopy)
			{
				const juce::String userMsg = detail.containsIgnoreCase("space")
					|| detail.containsIgnoreCase("full")
					? juce::String("Disk full, changes are not saved.")
					: juce::String("Changes could not be saved: ") + detail;
				juce::MessageManager::callAsync([handlerCopy, userMsg]() {
					handlerCopy(userMsg);
				});
			}
		}
	}
} // namespace

void SafeFileWriter::setErrorHandler(ErrorHandler handler)
{
	juce::ScopedLock sl(handlerLock());
	globalErrorHandler() = std::move(handler);
}

void SafeFileWriter::resetErrorNotification()
{
	gErrorNotified.store(false);
}

bool SafeFileWriter::writeFileSafely(const juce::File& target,
                                     const void* data,
                                     size_t numBytes,
                                     juce::String* outError)
{
	if (target == juce::File())
	{
		reportError(target, "invalid target path", outError);
		return false;
	}

	const juce::File parent = target.getParentDirectory();
	if (! parent.isDirectory())
	{
		const auto dirResult = parent.createDirectory();
		if (dirResult.failed())
		{
			reportError(target, dirResult.getErrorMessage(), outError);
			return false;
		}
	}

	juce::TemporaryFile tmp(target);
	{
		juce::FileOutputStream out(tmp.getFile());
		if (! out.openedOk())
		{
			reportError(target, out.getStatus().getErrorMessage().isNotEmpty()
			                    ? out.getStatus().getErrorMessage()
			                    : juce::String("failed to open temporary file"),
			            outError);
			return false;
		}

		if (numBytes > 0 && data != nullptr)
		{
			if (! out.write(data, numBytes))
			{
				reportError(target, out.getStatus().getErrorMessage().isNotEmpty()
				                    ? out.getStatus().getErrorMessage()
				                    : juce::String("write failed (disk full?)"),
				            outError);
				return false;
			}
		}

		out.flush();
		if (out.getStatus().failed())
		{
			reportError(target, out.getStatus().getErrorMessage().isNotEmpty()
			                    ? out.getStatus().getErrorMessage()
			                    : juce::String("flush failed (disk full?)"),
			            outError);
			return false;
		}
	}

	// Verify temporary file size matches expected payload.
	if (tmp.getFile().getSize() != static_cast<juce::int64>(numBytes))
	{
		reportError(target, "incomplete write (disk full?)", outError);
		return false;
	}

	// Keep a single backup of the previous non-empty file.
	if (target.existsAsFile() && target.getSize() > 0)
	{
		const juce::File backup = target.getSiblingFile(target.getFileName() + ".bak");
		if (! target.copyFileTo(backup))
			DBG("SafeFileWriter: warning - failed to update backup " << backup.getFullPathName());
	}

	if (! tmp.overwriteTargetFileWithTemporary())
	{
		reportError(target, "failed to replace target file", outError);
		return false;
	}

	return true;
}

bool SafeFileWriter::writeFileSafely(const juce::File& target,
                                     const juce::String& utf8Content,
                                     juce::String* outError)
{
	const char* utf8 = utf8Content.toRawUTF8();
	const size_t numBytes = utf8Content.getNumBytesAsUTF8();
	return writeFileSafely(target, utf8, numBytes, outError);
}
