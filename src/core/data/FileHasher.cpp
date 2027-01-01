#include "FileHasher.h"
#include "BackgroundJobs.h"

namespace
{
	uint64_t fnv1a64(const void* ptr, size_t size, uint64_t seed = 14695981039346656037ULL) noexcept
	{
		const auto* bytes = static_cast<const uint8_t*>(ptr);
		uint64_t h = seed;
		for (size_t i = 0; i < size; ++i)
		{
			h ^= static_cast<uint64_t>(bytes[i]);
			h *= 1099511628211ULL;
		}
		return h;
	}

	juce::String hashRange(juce::FileInputStream& stream, juce::int64 start, juce::int64 end)
	{
		const juce::int64 length = end - start;
		if (length <= 0)
			return {};

		constexpr juce::int64 chunkSize = 65536; // 64 KB
		juce::MemoryBlock data;

		if (length <= chunkSize * 2)
		{
			data.setSize(static_cast<size_t>(length));
			if (! stream.setPosition(start))
				return {};
			const int got = stream.read(data.getData(), static_cast<int>(length));
			if (got <= 0)
				return {};
			data.setSize(static_cast<size_t>(got), false);
		}
		else
		{
			juce::MemoryBlock head(static_cast<size_t>(chunkSize));
			if (! stream.setPosition(start))
				return {};
			const int headGot = stream.read(head.getData(), static_cast<int>(chunkSize));
			if (headGot <= 0)
				return {};

			juce::MemoryBlock tail(static_cast<size_t>(chunkSize));
			if (! stream.setPosition(end - chunkSize))
				return {};
			const int tailGot = stream.read(tail.getData(), static_cast<int>(chunkSize));
			if (tailGot <= 0)
				return {};

			data.append(head.getData(), static_cast<size_t>(headGot));
			data.append(tail.getData(), static_cast<size_t>(tailGot));
		}

		// Mix in the audio byte length for extra uniqueness.
		data.append(&length, sizeof(length));

		const uint64_t h = fnv1a64(data.getData(), data.getSize());
		return juce::String::toHexString(static_cast<juce::int64>(h));
	}

	juce::uint32 readBE32(const uint8_t* p) noexcept
	{
		return (static_cast<juce::uint32>(p[0]) << 24)
		     | (static_cast<juce::uint32>(p[1]) << 16)
		     | (static_cast<juce::uint32>(p[2]) << 8)
		     |  static_cast<juce::uint32>(p[3]);
	}

	juce::uint64 readBE64(const uint8_t* p) noexcept
	{
		return (static_cast<juce::uint64>(readBE32(p)) << 32)
		     |  static_cast<juce::uint64>(readBE32(p + 4));
	}

	bool isMp3Start(juce::FileInputStream& s, juce::int64 fileSize, juce::int64& audioStart, juce::int64& audioEnd)
	{
		audioStart = 0;
		audioEnd = fileSize;

		// Skip one or more leading ID3v2 tags.
		juce::int64 pos = 0;
		while (pos + 10 <= fileSize)
		{
			uint8_t hdr[10] = {};
			if (! s.setPosition(pos) || s.read(hdr, 10) != 10)
				break;
			if (hdr[0] != 'I' || hdr[1] != 'D' || hdr[2] != '3')
				break;
			// Syncsafe 28-bit integer size.
			const juce::int64 tagSize =
				  (static_cast<juce::int64>(hdr[6] & 0x7f) << 21)
				| (static_cast<juce::int64>(hdr[7] & 0x7f) << 14)
				| (static_cast<juce::int64>(hdr[8] & 0x7f) << 7)
				|  static_cast<juce::int64>(hdr[9] & 0x7f);
			const bool hasFooter = (hdr[5] & 0x10) != 0;
			const juce::int64 nextPos = pos + 10 + tagSize + (hasFooter ? 10 : 0);
			if (nextPos <= pos || nextPos > fileSize)
				break;
			pos = nextPos;
		}
		audioStart = pos;

		// Strip trailing ID3v1 tag (128 bytes starting with "TAG").
		juce::int64 end = fileSize;
		if (end - audioStart >= 128)
		{
			uint8_t tag[3] = {};
			if (s.setPosition(end - 128) && s.read(tag, 3) == 3
			    && tag[0] == 'T' && tag[1] == 'A' && tag[2] == 'G')
			{
				end -= 128;
			}
		}

		// Strip trailing APEv2 tag (footer is 32 bytes starting with "APETAGEX").
		if (end - audioStart >= 32)
		{
			uint8_t footer[32] = {};
			if (s.setPosition(end - 32) && s.read(footer, 32) == 32
			    && std::memcmp(footer, "APETAGEX", 8) == 0)
			{
				const juce::uint32 version =
					  static_cast<juce::uint32>(footer[8])
					| (static_cast<juce::uint32>(footer[9]) << 8)
					| (static_cast<juce::uint32>(footer[10]) << 16)
					| (static_cast<juce::uint32>(footer[11]) << 24);
				const juce::uint32 apeSize =
					  static_cast<juce::uint32>(footer[12])
					| (static_cast<juce::uint32>(footer[13]) << 8)
					| (static_cast<juce::uint32>(footer[14]) << 16)
					| (static_cast<juce::uint32>(footer[15]) << 24);
				const juce::uint32 flags =
					  static_cast<juce::uint32>(footer[20])
					| (static_cast<juce::uint32>(footer[21]) << 8)
					| (static_cast<juce::uint32>(footer[22]) << 16)
					| (static_cast<juce::uint32>(footer[23]) << 24);
				const bool hasHeader = (version == 2000) && ((flags & 0x80000000U) != 0);
				const juce::int64 totalApe = static_cast<juce::int64>(apeSize) + (hasHeader ? 32 : 0);
				if (totalApe >= 32 && end - totalApe >= audioStart)
					end -= totalApe;
			}
		}

		audioEnd = end;
		return audioEnd > audioStart;
	}

	bool parseFlacRange(juce::FileInputStream& s, juce::int64 fileSize, juce::int64& audioStart, juce::int64& audioEnd)
	{
		uint8_t magic[4] = {};
		if (! s.setPosition(0) || s.read(magic, 4) != 4)
			return false;
		if (std::memcmp(magic, "fLaC", 4) != 0)
			return false;

		juce::int64 pos = 4;
		for (int guard = 0; guard < 1024 && pos + 4 <= fileSize; ++guard)
		{
			uint8_t hdr[4] = {};
			if (! s.setPosition(pos) || s.read(hdr, 4) != 4)
				return false;
			const bool isLast = (hdr[0] & 0x80) != 0;
			const juce::int64 blockLen =
				  (static_cast<juce::int64>(hdr[1]) << 16)
				| (static_cast<juce::int64>(hdr[2]) << 8)
				|  static_cast<juce::int64>(hdr[3]);
			pos += 4 + blockLen;
			if (pos > fileSize)
				return false;
			if (isLast)
			{
				audioStart = pos;
				audioEnd = fileSize;
				return audioEnd > audioStart;
			}
		}
		return false;
	}

	bool parseMp4MdatRange(juce::FileInputStream& s, juce::int64 fileSize, juce::int64& audioStart, juce::int64& audioEnd)
	{
		// Quick check for an 'ftyp' box at offset 0.
		if (fileSize < 12)
			return false;
		uint8_t probe[8] = {};
		if (! s.setPosition(0) || s.read(probe, 8) != 8)
			return false;
		if (std::memcmp(probe + 4, "ftyp", 4) != 0)
			return false;

		juce::int64 pos = 0;
		for (int guard = 0; guard < 1024 && pos + 8 <= fileSize; ++guard)
		{
			uint8_t hdr[8] = {};
			if (! s.setPosition(pos) || s.read(hdr, 8) != 8)
				return false;
			juce::uint64 boxSize = readBE32(hdr);
			juce::int64 headerSize = 8;
			if (boxSize == 1)
			{
				uint8_t ext[8] = {};
				if (pos + 16 > fileSize || s.read(ext, 8) != 8)
					return false;
				boxSize = readBE64(ext);
				headerSize = 16;
			}
			else if (boxSize == 0)
			{
				boxSize = static_cast<juce::uint64>(fileSize - pos);
			}
			if (boxSize < static_cast<juce::uint64>(headerSize))
				return false;
			if (std::memcmp(hdr + 4, "mdat", 4) == 0)
			{
				audioStart = pos + headerSize;
				audioEnd = juce::jmin(fileSize, pos + static_cast<juce::int64>(boxSize));
				return audioEnd > audioStart;
			}
			const juce::int64 nextPos = pos + static_cast<juce::int64>(boxSize);
			if (nextPos <= pos || nextPos > fileSize)
				break;
			pos = nextPos;
		}
		return false;
	}
} // namespace

//==============================================================================

bool FileHasher::computeAudioRange(const juce::File& file,
                                   juce::int64& outStart,
                                   juce::int64& outEnd)
{
	outStart = 0;
	outEnd = 0;
	if (! file.existsAsFile())
		return false;

	const juce::int64 fileSize = file.getSize();
	if (fileSize <= 0)
		return false;

	juce::FileInputStream stream(file);
	if (! stream.openedOk())
		return false;

	outStart = 0;
	outEnd = fileSize;

	const juce::String ext = file.getFileExtension().toLowerCase();
	if (ext == ".flac")
	{
		if (parseFlacRange(stream, fileSize, outStart, outEnd))
			return true;
	}
	else if (ext == ".mp4" || ext == ".m4a" || ext == ".aac" || ext == ".alac")
	{
		if (parseMp4MdatRange(stream, fileSize, outStart, outEnd))
			return true;
	}
	else if (ext == ".mp3")
	{
		if (isMp3Start(stream, fileSize, outStart, outEnd))
			return true;
	}

	// Fallback: full file range (still strip ID3v2/ID3v1/APE if somehow misnamed).
	if (isMp3Start(stream, fileSize, outStart, outEnd))
		return true;

	outStart = 0;
	outEnd = fileSize;
	return outEnd > outStart;
}

juce::String FileHasher::computeLegacyHash(const juce::File& file)
{
	if (! file.existsAsFile())
		return {};

	const juce::int64 fileSize = file.getSize();
	if (fileSize <= 0)
		return {};

	juce::FileInputStream stream(file);
	if (! stream.openedOk())
		return {};

	return hashRange(stream, 0, fileSize);
}

juce::String FileHasher::computeHash(const juce::File& file)
{
	if (! file.existsAsFile())
		return {};

	const juce::int64 fileSize = file.getSize();
	if (fileSize <= 0)
		return {};

	juce::int64 audioStart = 0;
	juce::int64 audioEnd = fileSize;
	if (! computeAudioRange(file, audioStart, audioEnd))
		return {};

	juce::FileInputStream stream(file);
	if (! stream.openedOk())
		return {};

	const juce::String hex = hashRange(stream, audioStart, audioEnd);
	if (hex.isEmpty())
		return {};

	return juce::String(kAudioHashPrefix) + hex;
}

void FileHasher::computeHashAsync(juce::File file,
                                  std::function<void(juce::String)> onDone)
{
	if (! onDone)
		return;

	BackgroundJobs::instance().fileHashPool().addJob([f = std::move(file), cb = std::move(onDone)]() mutable {
		if (auto* job = juce::ThreadPoolJob::getCurrentThreadPoolJob())
			if (job->shouldExit())
				return;

		juce::String hash = FileHasher::computeHash(f);
		juce::MessageManager::callAsync([cb = std::move(cb), hash = std::move(hash)]() mutable {
			cb(std::move(hash));
		});
	});
}
