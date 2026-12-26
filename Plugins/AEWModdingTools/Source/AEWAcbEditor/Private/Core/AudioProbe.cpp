#include "AudioProbe.h"

#include <algorithm>
#include <cstring>
#include <vector>

namespace AcbCore
{
	namespace
	{
		constexpr uint32_t HcaFrameSamples = 1024;
		constexpr uint32_t HcaLoopDelay = 128;

		std::vector<uint8_t> ReadPrefix(const std::string& Path, size_t Count)
		{
			std::shared_ptr<ReadStream> Stream = OpenFileRead(Path);
			const size_t Available = size_t(std::min<uint64_t>(Stream->Size(), Count));
			return Stream->ReadVector(0, Available);
		}

		bool ChunkIs(const uint8_t* P, const char* Id)
		{
			for (int Index = 0; Index < 4; ++Index)
			{
				if ((P[Index] & 0x7F) != uint8_t(Id[Index]))
				{
					return false;
				}
			}
			return true;
		}

		long FindChunk(const std::vector<uint8_t>& Header, const char* Id)
		{
			for (size_t Index = 0; Index + 4 <= Header.size(); ++Index)
			{
				if (ChunkIs(Header.data() + Index, Id))
				{
					return long(Index);
				}
			}
			return -1;
		}

		uint32_t ReadBE24(const uint8_t* P)
		{
			return (uint32_t(P[0]) << 16) | (uint32_t(P[1]) << 8) | uint32_t(P[2]);
		}
	}

	std::optional<HcaHeader> ReadHcaHeader(ReadStream& Stream, uint64_t Offset, uint64_t Size)
	{
		if (Size < 8)
		{
			return std::nullopt;
		}
		const std::vector<uint8_t> Start = Stream.ReadVector(Offset, 8);
		const size_t HeaderSize = ReadBE16(Start.data() + 6);
		if (!ChunkIs(Start.data(), "HCA\0") || HeaderSize < 26 || HeaderSize > Size)
		{
			return std::nullopt;
		}
		HcaHeader Out;
		Out.Bytes = Stream.ReadVector(Offset, HeaderSize);
		const uint8_t* P = Out.Bytes.data();
		if (!ChunkIs(P + 8, "fmt\0"))
		{
			return std::nullopt;
		}
		Out.FrameCount = ReadBE32(P + 16);
		Out.EncoderDelay = ReadBE16(P + 20);
		const int64_t Samples = int64_t(Out.FrameCount) * HcaFrameSamples - Out.EncoderDelay - ReadBE16(P + 22);
		Out.NumSamples = uint32_t(std::max<int64_t>(Samples, 0));

		const size_t Limit = HeaderSize - 2;
		size_t At = 24;
		const auto Skip = [&](const char* Id, size_t ChunkSize)
		{
			if (At + ChunkSize <= Limit && ChunkIs(P + At, Id))
			{
				At += ChunkSize;
				return true;
			}
			return false;
		};
		if (!Skip("comp", 16) && !Skip("dec\0", 12))
		{
			return std::nullopt;
		}
		Skip("vbr\0", 8);
		Skip("ath\0", 6);
		Out.LoopAt = At;
		Out.LoopSize = Skip("loop", 16) ? 16 : 0;
		Skip("ciph", 6);
		Skip("rva\0", 8);
		if (At + 5 <= Limit && ChunkIs(P + At, "comm"))
		{
			At = std::min(Limit, At + 5 + P[At + 4]);
		}
		Out.End = At;
		return Out;
	}

	std::vector<uint8_t> HcaLoopOf(const HcaHeader& Header)
	{
		if (Header.LoopSize == 0)
		{
			return {};
		}
		const auto Start = Header.Bytes.begin() + Header.LoopAt + 4;
		return std::vector<uint8_t>(Start, Start + 12);
	}

	std::vector<uint8_t> MakeHcaLoop(const HcaHeader& Header, uint32_t LoopStart, uint32_t LoopEnd)
	{
		uint64_t Start = uint64_t(LoopStart) + Header.EncoderDelay;
		uint64_t End = uint64_t(std::min(LoopEnd, Header.NumSamples)) + Header.EncoderDelay;
		const uint64_t InFrame = Start % HcaFrameSamples;
		if (InFrame < HcaLoopDelay)
		{
			const uint64_t Shift = HcaLoopDelay - InFrame;
			Start += Shift;
			End = std::min<uint64_t>(End + Shift, uint64_t(Header.NumSamples) + Header.EncoderDelay);
		}
		if (End <= Start)
		{
			return {};
		}
		const uint64_t EndFrame = (End - 1) / HcaFrameSamples;
		std::vector<uint8_t> Loop;
		PutBE32(Loop, uint32_t(Start / HcaFrameSamples));
		PutBE32(Loop, uint32_t(EndFrame));
		PutBE16(Loop, uint16_t(Start % HcaFrameSamples));
		PutBE16(Loop, uint16_t((EndFrame + 1) * HcaFrameSamples - End));
		return Loop;
	}

	std::vector<uint8_t> WithHcaLoop(const HcaHeader& Header, const std::vector<uint8_t>& Loop)
	{
		const std::vector<uint8_t>& Old = Header.Bytes;
		const uint8_t Mask = Old[8] & 0x80;
		std::vector<uint8_t> Out(Old.begin(), Old.begin() + Header.LoopAt);
		const auto PutId = [&](const char* Id)
		{
			for (int Index = 0; Index < 4; ++Index)
			{
				Out.push_back(Id[Index] ? uint8_t(Id[Index]) | Mask : 0);
			}
		};
		if (!Loop.empty())
		{
			PutId("loop");
			Out.insert(Out.end(), Loop.begin(), Loop.end());
		}
		Out.insert(Out.end(), Old.begin() + Header.LoopAt + Header.LoopSize, Old.begin() + Header.End);
		const size_t Total = std::max(Old.size(), size_t(AlignUp(Out.size() + 6, 32)));
		if (Out.size() + 6 <= Total)
		{
			PutId("pad\0");
		}
		Out.resize(Total, 0);
		Out[6] = uint8_t(Total >> 8);
		Out[7] = uint8_t(Total);
		uint16_t Crc = 0;
		for (size_t Index = 0; Index + 2 < Total; ++Index)
		{
			Crc ^= uint16_t(Out[Index] << 8);
			for (int Bit = 0; Bit < 8; ++Bit)
			{
				Crc = uint16_t((Crc & 0x8000) ? (Crc << 1) ^ 0x8005 : Crc << 1);
			}
		}
		Out[Total - 2] = uint8_t(Crc >> 8);
		Out[Total - 1] = uint8_t(Crc);
		return Out;
	}

	std::optional<EncodeType> DetectEncodeType(const std::string& Utf8Path)
	{
		const std::vector<uint8_t> Head = ReadPrefix(Utf8Path, 4);
		if (Head.size() >= 4 && ChunkIs(Head.data(), "HCA\0"))
		{
			return EncodeType::HCA;
		}
		if (Head.size() >= 2 && Head[0] == 0x80 && Head[1] == 0x00)
		{
			return EncodeType::ADX;
		}
		return std::nullopt;
	}

	AudioInfo ProbeHca(const std::string& Utf8Path)
	{
		std::vector<uint8_t> Header = ReadPrefix(Utf8Path, 8);
		if (Header.size() < 8 || !ChunkIs(Header.data(), "HCA\0"))
		{
			throw AcbError(Utf8Path + ": not a valid HCA file (bad magic)");
		}
		const uint16_t HeaderSize = ReadBE16(Header.data() + 6);
		Header = ReadPrefix(Utf8Path, HeaderSize > 8 ? HeaderSize : 1024);

		const long Fmt = FindChunk(Header, "fmt\0");
		if (Fmt < 0 || size_t(Fmt) + 16 > Header.size())
		{
			throw AcbError(Utf8Path + ": no 'fmt' chunk in HCA header");
		}
		const uint8_t* F = Header.data() + Fmt;
		AudioInfo Info;
		Info.NumChannels = F[4];
		Info.SamplingRate = ReadBE24(F + 5);
		const uint32_t BlockCount = ReadBE32(F + 8);
		const uint32_t EncoderDelay = ReadBE16(F + 12);
		const uint32_t EncoderPadding = ReadBE16(F + 14);
		const int64_t Samples = int64_t(BlockCount) * 1024 - EncoderDelay - EncoderPadding;
		Info.NumSamples = uint32_t(std::max<int64_t>(Samples, 0));

		const long Loop = FindChunk(Header, "loop");
		if (Loop >= 0 && size_t(Loop) + 16 <= Header.size())
		{
			const uint8_t* L = Header.data() + Loop;
			const int64_t StartFrame = ReadBE32(L + 4);
			const int64_t EndFrame = ReadBE32(L + 8);
			const int64_t StartDelay = ReadBE16(L + 12);
			const int64_t EndPadding = ReadBE16(L + 14);
			int64_t Start = StartFrame * 1024 + StartDelay - EncoderDelay;
			int64_t End = (EndFrame + 1) * 1024 - EndPadding - EncoderDelay;
			Start = std::max<int64_t>(Start, 0);
			End = std::min<int64_t>(std::max<int64_t>(End, Start), Info.NumSamples);
			Info.LoopStart = uint32_t(Start);
			Info.LoopEnd = uint32_t(End);
		}
		return Info;
	}

	AudioInfo ProbeAdx(const std::string& Utf8Path)
	{
		const std::vector<uint8_t> Header = ReadPrefix(Utf8Path, 20);
		if (Header.size() < 20 || Header[0] != 0x80 || Header[1] != 0x00)
		{
			throw AcbError(Utf8Path + ": not a valid ADX file");
		}
		AudioInfo Info;
		Info.NumChannels = Header[7];
		Info.SamplingRate = ReadBE32(Header.data() + 8);
		Info.NumSamples = ReadBE32(Header.data() + 12);
		return Info;
	}

	AudioInfo ProbeAudioFile(const std::string& Utf8Path, EncodeType Type)
	{
		if (Type == EncodeType::HCA)
		{
			return ProbeHca(Utf8Path);
		}
		if (Type == EncodeType::ADX)
		{
			return ProbeAdx(Utf8Path);
		}
		throw AcbError("Can't probe this encode type -- pass channels/sample rate/sample count manually");
	}
}
