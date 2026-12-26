#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

// Reads the assets of packed UE 4.27 mods from the chunks that retoc's unpack-raw writes. Plain C++ so that it can be tested outside the editor.
namespace OldPack
{
	typedef std::vector<uint8_t> FBytes;

	struct FCursor
	{
		const uint8_t* Data = nullptr;
		size_t Size = 0;
		size_t Pos = 0;
		bool bBad = false;

		FCursor() {}
		FCursor(const uint8_t* InData, size_t InSize, size_t InPos = 0) : Data(InData), Size(InSize), Pos(InPos), bBad(InPos > InSize) {}

		bool Has(size_t Count) const { return !bBad && Count <= Size - Pos; }
		const uint8_t* Take(size_t Count);
		void Skip(size_t Count) { Take(Count); }

		template <typename T>
		T Get()
		{
			T Value = T();
			if (const uint8_t* Source = Take(sizeof(T)))
			{
				uint8_t* Target = reinterpret_cast<uint8_t*>(&Value);
				for (size_t Index = 0; Index < sizeof(T); ++Index)
				{
					Target[Index] = Source[Index];
				}
			}
			return Value;
		}

		// A count that has to fit in what is left when every item takes at least ItemSize bytes.
		size_t GetCount(size_t ItemSize);
	};

	struct FExport
	{
		std::string Name;
		uint64_t Outer = 0;
		uint64_t Class = 0;
		size_t Offset = 0;
		size_t Size = 0;

		bool IsMain() const { return (Outer >> 62) == 3; }
		int32_t OuterExport() const { return (Outer >> 62) == 0 ? static_cast<int32_t>(Outer) : -1; }
	};

	struct FPackage
	{
		std::string Name;		// "/Game/Folder/Asset"
		std::string Chunk;		// name of its chunk file
		FBytes Data;
		std::vector<std::string> Names;
		std::vector<uint64_t> Imports;
		std::vector<FExport> Exports;

		std::string NameAt(uint32_t Index, uint32_t Number) const;
		std::string GetName(FCursor& Cursor) const;
		int32_t MainExport() const;
		std::string AssetName() const;

		// Position after the tagged properties that start at Offset; 0 when they can't be read.
		size_t SkipProperties(size_t Offset, size_t End) const;

		// The value of a tagged property of an export; false when the export doesn't have it.
		bool FindProperty(const FExport& Export, const std::string& Property, FCursor& OutValue) const;

	private:
		size_t WalkProperties(size_t Offset, size_t End, const std::string* Wanted, FCursor* OutValue) const;
	};

	struct FMeshMaterial
	{
		int32_t Object = 0;		// package index: < 0 import, > 0 export
		std::string Slot;
	};

	struct FBone
	{
		std::string Name;
		int32_t Parent = -1;
		float Rotation[4];
		float Translation[3];
		float Scale[3];
	};

	struct FInfluence
	{
		uint16_t Bone = 0;		// index in FMesh::Bones
		float Weight = 0.f;
	};

	struct FSection
	{
		uint32_t Material = 0;
		uint32_t FirstIndex = 0;
		uint32_t Triangles = 0;
		uint32_t FirstVertex = 0;
		uint32_t Vertices = 0;
		int32_t ClothAsset = -1;
		bool bHasCloth = false;
		bool bCastShadow = true;
		bool bDisabled = false;
		std::vector<uint16_t> BoneMap;
	};

	struct FVertex
	{
		float Position[3];
		float TangentX[3];
		float TangentY[3];
		float TangentZ[3];
		float UVs[8][2];
		uint8_t Color[4];		// blue, green, red, alpha
	};

	struct FMesh
	{
		std::vector<FMeshMaterial> Materials;
		std::vector<FBone> Bones;
		std::vector<FSection> Sections;
		std::vector<uint32_t> Indices;
		std::vector<FVertex> Vertices;
		std::vector<std::vector<FInfluence>> Influences;
		uint32_t TexCoords = 0;
		uint32_t LODs = 0;
		bool bVertexColors = false;
	};

	struct FImage
	{
		int32_t Width = 0;
		int32_t Height = 0;
		std::string Format;
		FBytes BGRA;
	};

	class FPack
	{
	public:
		// Loads a whole chunk by the name of its file: the 24 hex digits of its id.
		typedef std::function<bool(const std::string& Chunk, FBytes& Out)> FReadFunc;
		// CityHash64
		typedef std::function<uint64_t(const char* Data, uint32_t Size)> FHashFunc;

		// Chunks: the file names in retoc's "chunks" folder.
		bool Open(const std::vector<std::string>& Chunks, FReadFunc InRead, FHashFunc InHash, std::string& OutError);

		const std::vector<FPackage>& GetPackages() const { return Packages; }
		const FPackage* FindPackage(const std::string& Name) const;

		// Package path ("/Game/Folder/Asset") of a package import, "" for script objects and unknown ones.
		std::string ResolveImport(const FPackage& Package, uint64_t Import);

		static bool IsScriptImport(uint64_t Import) { return (Import >> 62) == 1; }
		static uint64_t ImportHash(uint64_t Import) { return Import & ~(3ull << 62); }

		// Hash of an object path such as "/Script/Engine.Texture2D"; case doesn't matter.
		uint64_t HashPath(const std::string& Path) const;

		bool ReadMesh(const FPackage& Package, FMesh& Out, std::string& OutError) const;
		bool ReadImage(const FPackage& Package, FImage& Out, std::string& OutError) const;

	private:
		bool ReadBulk(const FPackage& Package, uint8_t Type, FBytes& Out) const;
		bool ParsePackage(FPackage& Package) const;
		void AddPath(const std::string& PackageName);

		std::vector<FPackage> Packages;
		std::unordered_map<uint64_t, std::string> Paths;

		FReadFunc Read;
		FHashFunc Hash;
	};
}
