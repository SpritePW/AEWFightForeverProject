#pragma once

#include "AcbIO.h"

#include <optional>
#include <string>
#include <vector>

namespace AcbCore
{
	enum class EncodeType : uint8_t
	{
		ADX = 0,
		HCA = 2,
		HCA_MX = 6,
		VAG = 7,
		ATRAC3 = 8,
		BCWAV = 9
	};

	struct AudioInfo
	{
		uint32_t NumChannels = 0;
		uint32_t SamplingRate = 0;
		uint32_t NumSamples = 0;
		std::optional<uint32_t> LoopStart;
		std::optional<uint32_t> LoopEnd;
	};

	std::optional<EncodeType> DetectEncodeType(const std::string& Utf8Path);

	struct HcaHeader
	{
		std::vector<uint8_t> Bytes;
		size_t LoopAt = 0;
		size_t LoopSize = 0;
		size_t End = 0;
		uint32_t FrameCount = 0;
		uint32_t EncoderDelay = 0;
		uint32_t NumSamples = 0;
	};

	std::optional<HcaHeader> ReadHcaHeader(ReadStream& Stream, uint64_t Offset, uint64_t Size);
	std::vector<uint8_t> MakeHcaLoop(const HcaHeader& Header, uint32_t LoopStart, uint32_t LoopEnd);
	std::vector<uint8_t> HcaLoopOf(const HcaHeader& Header);
	std::vector<uint8_t> WithHcaLoop(const HcaHeader& Header, const std::vector<uint8_t>& Loop);

	AudioInfo ProbeHca(const std::string& Utf8Path);
	AudioInfo ProbeAdx(const std::string& Utf8Path);
	AudioInfo ProbeAudioFile(const std::string& Utf8Path, EncodeType Type);
}
