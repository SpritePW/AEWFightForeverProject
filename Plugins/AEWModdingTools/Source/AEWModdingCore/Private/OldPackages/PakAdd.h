#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace PakAdd
{
	typedef std::vector<uint8_t> FBytes;

	struct FChunk
	{
		std::string Id;
		FBytes Data;
	};

	struct FPackage
	{
		std::string Name;
		uint64_t Id = 0;
		uint64_t Size = 0;
		int32_t Exports = 0;
		int32_t Bundles = 0;
		uint32_t LoadOrder = 0;
		std::vector<uint64_t> Imports;
		std::vector<FChunk> Chunks;
	};

	bool FindEntry(const FBytes& Header, uint64_t Id, FPackage& Out, std::string& OutError);

	void Save(const FPackage& Package, FBytes& Out);
	bool Load(const FBytes& Data, FPackage& Out);

	typedef uint64_t (*FHashFunc)(const char* Data, uint32_t Size);

	bool Rename(FPackage& Package, const std::string& NewName, uint64_t NewId, FHashFunc Hash, std::string& OutError);

	struct FContainer
	{
		FBytes Toc;
		uint64_t DataSize = 0;
		std::string ContentRoot;

		std::function<bool(uint64_t Offset, uint32_t Size, FBytes& Out)> ReadData;
		std::function<bool(const std::string& ChunkId, FBytes& Out)> Unpack;
		std::function<void(const FBytes& Data, uint8_t (&OutHash)[20])> Sha1;
	};

	typedef std::function<bool(uint64_t Id, FPackage& Out)> FFindFunc;

	bool Add(const FContainer& Container, const FFindFunc& Find, FBytes& OutToc, FBytes& OutData, std::vector<std::string>& OutAdded, std::string& OutError);

	std::string ToHex(const std::string& Bytes);
	bool FromHex(const std::string& Hex, std::string& Out);
}
