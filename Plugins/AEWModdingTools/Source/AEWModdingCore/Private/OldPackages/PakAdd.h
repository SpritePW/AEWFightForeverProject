#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

// Adds cooked packages, byte for byte, to a finished UE 4.27 container. Plain C++ so that it can be tested outside the editor.
namespace PakAdd
{
	typedef std::vector<uint8_t> FBytes;

	struct FChunk
	{
		std::string Id;			// 12 bytes
		FBytes Data;
	};

	// A cooked package of another mod, with what the game has to know before it can load it.
	struct FPackage
	{
		std::string Name;		// "/Game/Folder/Asset"
		uint64_t Id = 0;
		uint64_t Size = 0;
		int32_t Exports = 0;
		int32_t Bundles = 0;
		uint32_t LoadOrder = 0;
		std::vector<uint64_t> Imports;
		std::vector<FChunk> Chunks;
	};

	// Reads what the container header says about a package.
	bool FindEntry(const FBytes& Header, uint64_t Id, FPackage& Out, std::string& OutError);

	void Save(const FPackage& Package, FBytes& Out);
	bool Load(const FBytes& Data, FPackage& Out);

	// CityHash64
	typedef uint64_t (*FHashFunc)(const char* Data, uint32_t Size);

	// Gives the package another folder, so that several mods can have their own copy. The asset's own name has to stay the same.
	bool Rename(FPackage& Package, const std::string& NewName, uint64_t NewId, FHashFunc Hash, std::string& OutError);

	struct FContainer
	{
		FBytes Toc;				// the .utoc file
		uint64_t DataSize = 0;	// size of the .ucas file
		std::string ContentRoot;	// "../../../Project/Content/"

		std::function<bool(uint64_t Offset, uint32_t Size, FBytes& Out)> ReadData;		// from the .ucas file
		std::function<bool(const std::string& ChunkId, FBytes& Out)> Unpack;			// a compressed chunk, by its 24 hex digits
		std::function<void(const FBytes& Data, uint8_t (&OutHash)[20])> Sha1;
	};

	// Asked for every package the container has or links to: true when it has to come from Out.
	typedef std::function<bool(uint64_t Id, FPackage& Out)> FFindFunc;

	// Puts the packages that Find knows into the container, in place of those it has under the same name.
	// OutToc: the new .utoc. OutData: goes to the end of the .ucas. OutAdded: what was added; empty = nothing to do.
	bool Add(const FContainer& Container, const FFindFunc& Find, FBytes& OutToc, FBytes& OutData, std::vector<std::string>& OutAdded, std::string& OutError);

	std::string ToHex(const std::string& Bytes);
	bool FromHex(const std::string& Hex, std::string& Out);
}
