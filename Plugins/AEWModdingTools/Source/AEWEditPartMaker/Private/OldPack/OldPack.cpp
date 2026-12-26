#include "OldPack.h"

#include <cmath>
#include <cstring>

namespace OldPack
{
	namespace
	{
		uint64_t LittleEndian(const uint8_t* In, int32_t Count)
		{
			uint64_t Value = 0;
			for (int32_t Index = Count - 1; Index >= 0; --Index)
			{
				Value = (Value << 8) | In[Index];
			}
			return Value;
		}

		void AppendUtf8(std::string& Out, uint32_t Code)
		{
			if (Code < 0x80)
			{
				Out += static_cast<char>(Code);
			}
			else if (Code < 0x800)
			{
				Out += static_cast<char>(0xc0 | (Code >> 6));
				Out += static_cast<char>(0x80 | (Code & 0x3f));
			}
			else if (Code < 0x10000)
			{
				Out += static_cast<char>(0xe0 | (Code >> 12));
				Out += static_cast<char>(0x80 | ((Code >> 6) & 0x3f));
				Out += static_cast<char>(0x80 | (Code & 0x3f));
			}
			else
			{
				Out += static_cast<char>(0xf0 | (Code >> 18));
				Out += static_cast<char>(0x80 | ((Code >> 12) & 0x3f));
				Out += static_cast<char>(0x80 | ((Code >> 6) & 0x3f));
				Out += static_cast<char>(0x80 | (Code & 0x3f));
			}
		}

		std::string FromUtf16(const uint8_t* In, size_t Count)
		{
			std::string Out;
			for (size_t Index = 0; Index < Count; ++Index)
			{
				uint32_t Code = In[Index * 2] | (In[Index * 2 + 1] << 8);
				if (Code >= 0xd800 && Code < 0xdc00 && Index + 1 < Count)
				{
					const uint32_t Low = In[Index * 2 + 2] | (In[Index * 2 + 3] << 8);
					Code = 0x10000 + ((Code - 0xd800) << 10) + (Low - 0xdc00);
					++Index;
				}
				AppendUtf8(Out, Code);
			}
			return Out;
		}

		std::vector<uint8_t> ToUtf16(const std::string& In)
		{
			std::vector<uint8_t> Out;
			Out.reserve(In.size() * 2);
			auto Put = [&Out](uint32_t Unit)
			{
				Out.push_back(static_cast<uint8_t>(Unit & 0xff));
				Out.push_back(static_cast<uint8_t>((Unit >> 8) & 0xff));
			};
			for (size_t Index = 0; Index < In.size();)
			{
				const uint8_t First = static_cast<uint8_t>(In[Index]);
				const size_t Length = First < 0x80 ? 1 : First < 0xe0 ? 2 : First < 0xf0 ? 3 : 4;
				uint32_t Code = Length == 1 ? First : First & (0x7f >> Length);
				for (size_t Part = 1; Part < Length && Index + Part < In.size(); ++Part)
				{
					Code = (Code << 6) | (static_cast<uint8_t>(In[Index + Part]) & 0x3f);
				}
				Index += Length;
				if (Code >= 0x10000)
				{
					Put(0xd800 + ((Code - 0x10000) >> 10));
					Put(0xdc00 + ((Code - 0x10000) & 0x3ff));
				}
				else
				{
					Put(Code);
				}
			}
			return Out;
		}

		float HalfToFloat(uint16_t Half)
		{
			const int32_t Exponent = (Half >> 10) & 0x1f;
			const int32_t Mantissa = Half & 0x3ff;
			float Value;
			if (Exponent == 0)
			{
				Value = std::ldexp(static_cast<float>(Mantissa), -24);
			}
			else
			{
				// Unreal has no infinities in its halves; the largest exponent is clamped.
				Value = std::ldexp(static_cast<float>(Mantissa + 1024), (Exponent == 31 ? 30 : Exponent) - 25);
			}
			return (Half & 0x8000) ? -Value : Value;
		}

		struct FBulkArray
		{
			uint32_t ItemSize = 0;
			uint32_t Count = 0;
			const uint8_t* Data = nullptr;
		};

		bool GetBulkArray(FCursor& Cursor, FBulkArray& Out)
		{
			const int32_t ItemSize = Cursor.Get<int32_t>();
			const int32_t Count = Cursor.Get<int32_t>();
			if (Cursor.bBad || ItemSize < 0 || ItemSize > 1024 || Count < 0)
			{
				Cursor.bBad = true;
				return false;
			}
			Out.ItemSize = static_cast<uint32_t>(ItemSize);
			Out.Count = static_cast<uint32_t>(Count);
			Out.Data = Cursor.Take(static_cast<size_t>(ItemSize) * static_cast<size_t>(Count));
			return Out.Data != nullptr;
		}

		void Unpack565(uint16_t Color, int32_t* Out)
		{
			const int32_t R = (Color >> 11) & 31;
			const int32_t G = (Color >> 5) & 63;
			const int32_t B = Color & 31;
			Out[0] = (R << 3) | (R >> 2);
			Out[1] = (G << 2) | (G >> 4);
			Out[2] = (B << 3) | (B >> 2);
		}

		// 16 pixels, BGRA. bFourColors: DXT5 blocks never use the transparent mode.
		void DecodeColorBlock(const uint8_t* In, uint8_t* Out, bool bFourColors)
		{
			const uint16_t C0 = static_cast<uint16_t>(In[0] | (In[1] << 8));
			const uint16_t C1 = static_cast<uint16_t>(In[2] | (In[3] << 8));
			int32_t Colors[4][4] = {};
			Unpack565(C0, Colors[0]);
			Unpack565(C1, Colors[1]);
			Colors[0][3] = Colors[1][3] = Colors[2][3] = Colors[3][3] = 255;
			const bool bOpaque = bFourColors || C0 > C1;
			for (int32_t Channel = 0; Channel < 3; ++Channel)
			{
				if (bOpaque)
				{
					Colors[2][Channel] = (2 * Colors[0][Channel] + Colors[1][Channel] + 1) / 3;
					Colors[3][Channel] = (Colors[0][Channel] + 2 * Colors[1][Channel] + 1) / 3;
				}
				else
				{
					Colors[2][Channel] = (Colors[0][Channel] + Colors[1][Channel]) / 2;
					Colors[3][Channel] = 0;
				}
			}
			if (!bOpaque)
			{
				Colors[3][3] = 0;
			}
			const uint32_t Bits = static_cast<uint32_t>(LittleEndian(In + 4, 4));
			for (int32_t Pixel = 0; Pixel < 16; ++Pixel)
			{
				const int32_t* Color = Colors[(Bits >> (Pixel * 2)) & 3];
				Out[Pixel * 4 + 0] = static_cast<uint8_t>(Color[2]);
				Out[Pixel * 4 + 1] = static_cast<uint8_t>(Color[1]);
				Out[Pixel * 4 + 2] = static_cast<uint8_t>(Color[0]);
				Out[Pixel * 4 + 3] = static_cast<uint8_t>(Color[3]);
			}
		}

		void DecodeAlphaBlock(const uint8_t* In, uint8_t* Out)
		{
			const int32_t A0 = In[0];
			const int32_t A1 = In[1];
			int32_t Values[8] = { A0, A1, 0, 0, 0, 0, 0, 255 };
			if (A0 > A1)
			{
				for (int32_t Step = 1; Step < 7; ++Step)
				{
					Values[Step + 1] = ((7 - Step) * A0 + Step * A1 + 3) / 7;
				}
			}
			else
			{
				for (int32_t Step = 1; Step < 5; ++Step)
				{
					Values[Step + 1] = ((5 - Step) * A0 + Step * A1 + 2) / 5;
				}
			}
			const uint64_t Bits = LittleEndian(In + 2, 6);
			for (int32_t Pixel = 0; Pixel < 16; ++Pixel)
			{
				Out[Pixel] = static_cast<uint8_t>(Values[(Bits >> (Pixel * 3)) & 7]);
			}
		}

		bool DecodeImage(const std::string& Format, const uint8_t* In, size_t InSize, int32_t Width, int32_t Height, FBytes& Out)
		{
			const size_t Pixels = static_cast<size_t>(Width) * static_cast<size_t>(Height);
			if (Format == "PF_B8G8R8A8")
			{
				if (InSize < Pixels * 4)
				{
					return false;
				}
				Out.assign(In, In + Pixels * 4);
				return true;
			}
			if (Format == "PF_G8")
			{
				if (InSize < Pixels)
				{
					return false;
				}
				Out.resize(Pixels * 4);
				for (size_t Pixel = 0; Pixel < Pixels; ++Pixel)
				{
					Out[Pixel * 4 + 0] = Out[Pixel * 4 + 1] = Out[Pixel * 4 + 2] = In[Pixel];
					Out[Pixel * 4 + 3] = 255;
				}
				return true;
			}

			const bool bDXT1 = Format == "PF_DXT1";
			const bool bDXT5 = Format == "PF_DXT5";
			const bool bBC5 = Format == "PF_BC5";
			if (!bDXT1 && !bDXT5 && !bBC5)
			{
				return false;
			}
			const size_t BytesPerBlock = bDXT1 ? 8 : 16;
			const int32_t BlocksX = (Width + 3) / 4;
			const int32_t BlocksY = (Height + 3) / 4;
			if (InSize < static_cast<size_t>(BlocksX) * static_cast<size_t>(BlocksY) * BytesPerBlock)
			{
				return false;
			}
			Out.resize(Pixels * 4);
			uint8_t Block[64];
			uint8_t First[16];
			uint8_t Second[16];
			for (int32_t BlockY = 0; BlockY < BlocksY; ++BlockY)
			{
				for (int32_t BlockX = 0; BlockX < BlocksX; ++BlockX, In += BytesPerBlock)
				{
					if (bBC5)
					{
						DecodeAlphaBlock(In, First);
						DecodeAlphaBlock(In + 8, Second);
						for (int32_t Pixel = 0; Pixel < 16; ++Pixel)
						{
							const float X = First[Pixel] / 127.5f - 1.f;
							const float Y = Second[Pixel] / 127.5f - 1.f;
							const float ZZ = 1.f - X * X - Y * Y;
							const float Z = ZZ > 0.f ? std::sqrt(ZZ) : 0.f;
							Block[Pixel * 4 + 0] = static_cast<uint8_t>((Z + 1.f) * 127.5f + 0.5f);
							Block[Pixel * 4 + 1] = Second[Pixel];
							Block[Pixel * 4 + 2] = First[Pixel];
							Block[Pixel * 4 + 3] = 255;
						}
					}
					else
					{
						DecodeColorBlock(bDXT5 ? In + 8 : In, Block, bDXT5);
						if (bDXT5)
						{
							DecodeAlphaBlock(In, First);
							for (int32_t Pixel = 0; Pixel < 16; ++Pixel)
							{
								Block[Pixel * 4 + 3] = First[Pixel];
							}
						}
					}
					for (int32_t Y = 0; Y < 4 && BlockY * 4 + Y < Height; ++Y)
					{
						const int32_t Count = Width - BlockX * 4 < 4 ? Width - BlockX * 4 : 4;
						std::memcpy(&Out[(static_cast<size_t>(BlockY * 4 + Y) * Width + BlockX * 4) * 4], Block + Y * 16, static_cast<size_t>(Count) * 4);
					}
				}
			}
			return true;
		}
	}

	const uint8_t* FCursor::Take(size_t Count)
	{
		if (!Has(Count))
		{
			bBad = true;
			return nullptr;
		}
		const uint8_t* Result = Data + Pos;
		Pos += Count;
		return Result;
	}

	size_t FCursor::GetCount(size_t ItemSize)
	{
		const int32_t Count = Get<int32_t>();
		if (bBad || Count < 0 || static_cast<size_t>(Count) > (Size - Pos) / (ItemSize ? ItemSize : 1))
		{
			bBad = true;
			return 0;
		}
		return static_cast<size_t>(Count);
	}

	std::string FPackage::NameAt(uint32_t Index, uint32_t Number) const
	{
		Index &= 0x3fffffffu;
		if (Index >= Names.size())
		{
			return std::string();
		}
		return Number == 0 ? Names[Index] : Names[Index] + "_" + std::to_string(Number - 1);
	}

	std::string FPackage::GetName(FCursor& Cursor) const
	{
		const uint32_t Index = Cursor.Get<uint32_t>();
		const uint32_t Number = Cursor.Get<uint32_t>();
		if ((Index & 0x3fffffffu) >= Names.size())
		{
			Cursor.bBad = true;
		}
		return NameAt(Index, Number);
	}

	std::string FPackage::AssetName() const
	{
		return Name.substr(Name.rfind('/') + 1);
	}

	int32_t FPackage::MainExport() const
	{
		int32_t First = -1;
		const std::string Wanted = AssetName();
		for (size_t Index = 0; Index < Exports.size(); ++Index)
		{
			if (Exports[Index].IsMain())
			{
				if (Exports[Index].Name == Wanted)
				{
					return static_cast<int32_t>(Index);
				}
				if (First < 0)
				{
					First = static_cast<int32_t>(Index);
				}
			}
		}
		return First;
	}

	size_t FPackage::SkipProperties(size_t Offset, size_t End) const
	{
		return WalkProperties(Offset, End, nullptr, nullptr);
	}

	bool FPackage::FindProperty(const FExport& Export, const std::string& Property, FCursor& OutValue) const
	{
		OutValue = FCursor();
		WalkProperties(Export.Offset, Export.Offset + Export.Size, &Property, &OutValue);
		return OutValue.Data != nullptr;
	}

	size_t FPackage::WalkProperties(size_t Offset, size_t End, const std::string* Wanted, FCursor* OutValue) const
	{
		FCursor Cursor(Data.data(), End <= Data.size() ? End : Data.size(), Offset);
		while (!Cursor.bBad)
		{
			const std::string Property = GetName(Cursor);
			if (Property == "None")
			{
				return Cursor.bBad ? 0 : Cursor.Pos;
			}
			const std::string Type = GetName(Cursor);
			const int32_t ValueSize = Cursor.Get<int32_t>();
			Cursor.Skip(4);
			if (ValueSize < 0)
			{
				return 0;
			}
			if (Type == "StructProperty")
			{
				Cursor.Skip(8 + 16);
			}
			else if (Type == "BoolProperty")
			{
				// The value is part of the tag.
				if (Wanted && Property == *Wanted && Cursor.Has(1))
				{
					*OutValue = FCursor(Data.data(), Cursor.Pos + 1, Cursor.Pos);
					return Cursor.Pos;
				}
				Cursor.Skip(1);
			}
			else if (Type == "ByteProperty" || Type == "EnumProperty" || Type == "ArrayProperty" || Type == "SetProperty")
			{
				Cursor.Skip(8);
			}
			else if (Type == "MapProperty")
			{
				Cursor.Skip(16);
			}
			if (Cursor.Get<uint8_t>() != 0)
			{
				Cursor.Skip(16);
			}
			if (Wanted && Property == *Wanted && Cursor.Has(static_cast<size_t>(ValueSize)))
			{
				*OutValue = FCursor(Data.data(), Cursor.Pos + static_cast<size_t>(ValueSize), Cursor.Pos);
				return Cursor.Pos;
			}
			Cursor.Skip(static_cast<size_t>(ValueSize));
		}
		return 0;
	}

	bool FPack::Open(const std::vector<std::string>& Chunks, FReadFunc InRead, FHashFunc InHash, std::string& OutError)
	{
		Read = InRead;
		Hash = InHash;
		Packages.clear();
		Paths.clear();

		for (const std::string& Chunk : Chunks)
		{
			if (Chunk.size() != 24 || Chunk.compare(22, 2, "02") != 0)
			{
				continue;
			}
			FPackage Package;
			Package.Chunk = Chunk;
			if (!Read(Chunk, Package.Data))
			{
				OutError = "Asset " + Chunk + " can't be read.";
				return false;
			}
			if (!ParsePackage(Package))
			{
				OutError = "Asset " + Chunk + " has an unknown layout. Is this mod for Unreal 4.27?";
				return false;
			}
			Packages.push_back(std::move(Package));
		}
		if (Packages.empty())
		{
			OutError = "There are no assets in this mod.";
			return false;
		}
		for (const FPackage& Package : Packages)
		{
			AddPath(Package.Name);
		}
		for (const FPackage& Package : Packages)
		{
			for (const std::string& Candidate : Package.Names)
			{
				if (Candidate.size() > 1 && Candidate[0] == '/' && Candidate.compare(0, 8, "/Script/") != 0)
				{
					AddPath(Candidate);
				}
			}
		}
		return true;
	}

	const FPackage* FPack::FindPackage(const std::string& Name) const
	{
		const uint64_t Wanted = HashPath(Name);
		for (const FPackage& Package : Packages)
		{
			if (Package.Name.size() == Name.size() && HashPath(Package.Name) == Wanted)
			{
				return &Package;
			}
		}
		return nullptr;
	}

	bool FPack::ReadBulk(const FPackage& Package, uint8_t Type, FBytes& Out) const
	{
		// Same id as the asset, only the type at the end differs.
		return Read(Package.Chunk.substr(0, 23) + static_cast<char>('0' + Type), Out);
	}

	bool FPack::ParsePackage(FPackage& Package) const
	{
		FCursor Header(Package.Data.data(), Package.Data.size());
		const uint32_t NameIndex = Header.Get<uint32_t>();
		const uint32_t NameNumber = Header.Get<uint32_t>();
		Header.Skip(16);
		const uint32_t NamesOffset = Header.Get<uint32_t>();
		const uint32_t NamesSize = Header.Get<uint32_t>();
		Header.Skip(8);
		const uint32_t ImportOffset = Header.Get<uint32_t>();
		const uint32_t ExportOffset = Header.Get<uint32_t>();
		const uint32_t BundleOffset = Header.Get<uint32_t>();
		const uint32_t GraphOffset = Header.Get<uint32_t>();
		const uint32_t GraphSize = Header.Get<uint32_t>();
		const size_t Total = Package.Data.size();
		if (Header.bBad || NamesSize > Total || NamesOffset > Total - NamesSize || ImportOffset > ExportOffset || ExportOffset > BundleOffset
			|| BundleOffset > GraphOffset || GraphOffset > Total || GraphSize > Total - GraphOffset)
		{
			return false;
		}

		FCursor NameCursor(Package.Data.data(), static_cast<size_t>(NamesOffset) + NamesSize, NamesOffset);
		while (NameCursor.Has(2))
		{
			const uint8_t High = NameCursor.Get<uint8_t>();
			const uint8_t Low = NameCursor.Get<uint8_t>();
			const size_t Length = static_cast<size_t>((High & 0x7f) << 8 | Low);
			if (High & 0x80)
			{
				NameCursor.Skip(NameCursor.Pos & 1);
				if (const uint8_t* Wide = NameCursor.Take(Length * 2))
				{
					Package.Names.push_back(FromUtf16(Wide, Length));
				}
			}
			else if (const uint8_t* Ansi = NameCursor.Take(Length))
			{
				Package.Names.push_back(std::string(reinterpret_cast<const char*>(Ansi), Length));
			}
		}
		if (NameCursor.bBad)
		{
			return false;
		}
		Package.Name = Package.NameAt(NameIndex, NameNumber);

		FCursor ImportCursor(Package.Data.data(), ExportOffset, ImportOffset);
		while (ImportCursor.Has(8))
		{
			Package.Imports.push_back(ImportCursor.Get<uint64_t>());
		}

		FCursor ExportCursor(Package.Data.data(), BundleOffset, ExportOffset);
		while (ExportCursor.Has(72))
		{
			FExport Export;
			ExportCursor.Skip(8);
			Export.Size = static_cast<size_t>(ExportCursor.Get<uint64_t>());
			Export.Name = Package.GetName(ExportCursor);
			Export.Outer = ExportCursor.Get<uint64_t>();
			Export.Class = ExportCursor.Get<uint64_t>();
			ExportCursor.Skip(32);
			Package.Exports.push_back(Export);
		}

		// The data of the exports follows the header in the order of the "serialize" commands of the bundles.
		const size_t EntryBytes = Package.Exports.size() * 2 * 8;
		if (EntryBytes > static_cast<size_t>(GraphOffset) - BundleOffset)
		{
			return false;
		}
		FCursor EntryCursor(Package.Data.data(), GraphOffset, GraphOffset - EntryBytes);
		size_t DataOffset = static_cast<size_t>(GraphOffset) + GraphSize;
		while (EntryCursor.Has(8))
		{
			const uint32_t ExportIndex = EntryCursor.Get<uint32_t>();
			const uint32_t Command = EntryCursor.Get<uint32_t>();
			if (ExportIndex >= Package.Exports.size() || Command > 1)
			{
				return false;
			}
			if (Command == 1)
			{
				FExport& Export = Package.Exports[ExportIndex];
				if (Export.Size > Total || DataOffset > Total - Export.Size)
				{
					return false;
				}
				Export.Offset = DataOffset;
				DataOffset += Export.Size;
			}
		}
		return !Package.Exports.empty() && !Package.Name.empty();
	}

	uint64_t FPack::HashPath(const std::string& Path) const
	{
		std::string Lower = Path;
		for (char& Char : Lower)
		{
			if (Char >= 'A' && Char <= 'Z')
			{
				Char = static_cast<char>(Char + ('a' - 'A'));
			}
			else if (Char == '.' || Char == ':')
			{
				Char = '/';
			}
		}
		const std::vector<uint8_t> Wide = ToUtf16(Lower);
		return Hash(reinterpret_cast<const char*>(Wide.data()), static_cast<uint32_t>(Wide.size())) & ~(3ull << 62);
	}

	void FPack::AddPath(const std::string& PackageName)
	{
		Paths.emplace(HashPath(PackageName + "." + PackageName.substr(PackageName.rfind('/') + 1)), PackageName);
	}

	std::string FPack::ResolveImport(const FPackage& Package, uint64_t Import)
	{
		if ((Import >> 62) != 2)
		{
			return std::string();
		}
		const uint64_t Wanted = ImportHash(Import);
		auto Found = Paths.find(Wanted);
		if (Found != Paths.end())
		{
			return Found->second;
		}
		// "MM_Hair_2" is stored as "MM_Hair" and a number that only the game's loader knows, so the usual numbers are tried.
		for (const std::string& Candidate : Package.Names)
		{
			if (Candidate.size() < 2 || Candidate[0] != '/' || Candidate.compare(0, 8, "/Script/") == 0)
			{
				continue;
			}
			const std::string Asset = Candidate.substr(Candidate.rfind('/') + 1);
			for (int32_t Number = 0; Number < 1000; ++Number)
			{
				const std::string Suffix = "_" + std::to_string(Number);
				if (HashPath(Candidate + Suffix + "." + Asset + Suffix) == Wanted)
				{
					Paths.emplace(Wanted, Candidate + Suffix);
					return Candidate + Suffix;
				}
			}
		}
		Paths.emplace(Wanted, std::string());
		return std::string();
	}

	bool FPack::ReadMesh(const FPackage& Package, FMesh& Out, std::string& OutError) const
	{
		const int32_t Main = Package.MainExport();
		if (Main < 0)
		{
			OutError = "No mesh in this package.";
			return false;
		}
		const FExport& Export = Package.Exports[static_cast<size_t>(Main)];
		const size_t End = Export.Offset + Export.Size;
		const size_t Start = Package.SkipProperties(Export.Offset, End);
		if (Start == 0)
		{
			OutError = "The mesh's properties can't be read.";
			return false;
		}
		OutError = "The mesh has an unknown layout.";

		FCursor Cursor(Package.Data.data(), End, Start);
		if (Cursor.Get<uint32_t>() != 0)
		{
			Cursor.Skip(16);
		}
		Cursor.Skip(2 + 28);

		const size_t MaterialCount = Cursor.GetCount(16);
		for (size_t Index = 0; Index < MaterialCount && !Cursor.bBad; ++Index)
		{
			FMeshMaterial Material;
			Material.Object = Cursor.Get<int32_t>();
			Material.Slot = Package.GetName(Cursor);
			if (Cursor.Get<uint32_t>() != 0)
			{
				Cursor.Skip(8);
			}
			Cursor.Skip(24);
			Out.Materials.push_back(Material);
		}

		const size_t BoneCount = Cursor.GetCount(12);
		for (size_t Index = 0; Index < BoneCount && !Cursor.bBad; ++Index)
		{
			FBone Bone = FBone();
			Bone.Name = Package.GetName(Cursor);
			Bone.Parent = Cursor.Get<int32_t>();
			if (Bone.Parent >= static_cast<int32_t>(Index) || (Index > 0 && Bone.Parent < 0))
			{
				return false;
			}
			Out.Bones.push_back(Bone);
		}
		if (Cursor.GetCount(40) != BoneCount || Cursor.bBad)
		{
			return false;
		}
		for (FBone& Bone : Out.Bones)
		{
			for (float& Value : Bone.Rotation) Value = Cursor.Get<float>();
			for (float& Value : Bone.Translation) Value = Cursor.Get<float>();
			for (float& Value : Bone.Scale) Value = Cursor.Get<float>();
		}
		Cursor.Skip(Cursor.GetCount(12) * 12);

		if (Cursor.Get<int32_t>() != 1)
		{
			return false;
		}
		Out.LODs = static_cast<uint32_t>(Cursor.GetCount(8));
		if (Cursor.bBad || Out.LODs == 0)
		{
			return false;
		}

		// Only the first LOD is needed.
		Cursor.Skip(2);
		const int32_t CookedOut = Cursor.Get<int32_t>();
		const int32_t Inlined = Cursor.Get<int32_t>();
		Cursor.Skip(Cursor.GetCount(2) * 2);
		if (CookedOut != 0 || Inlined != 1)
		{
			OutError = "The mesh's first LOD isn't stored with it.";
			return false;
		}
		const size_t SectionCount = Cursor.GetCount(40);
		for (size_t Index = 0; Index < SectionCount && !Cursor.bBad; ++Index)
		{
			FSection Section;
			Cursor.Skip(2);
			Section.Material = Cursor.Get<uint16_t>();
			Section.FirstIndex = Cursor.Get<uint32_t>();
			Section.Triangles = Cursor.Get<uint32_t>();
			Cursor.Skip(4 + 1);
			Section.bCastShadow = Cursor.Get<uint32_t>() != 0;
			Section.FirstVertex = Cursor.Get<uint32_t>();
			const size_t ClothVertices = Cursor.GetCount(64);
			Section.bHasCloth = ClothVertices > 0;
			Cursor.Skip(ClothVertices * 64);
			const size_t MapCount = Cursor.GetCount(2);
			for (size_t MapIndex = 0; MapIndex < MapCount; ++MapIndex)
			{
				Section.BoneMap.push_back(Cursor.Get<uint16_t>());
			}
			Section.Vertices = Cursor.Get<uint32_t>();
			Cursor.Skip(4);
			Section.ClothAsset = Cursor.Get<int16_t>();
			Cursor.Skip(20);
			Cursor.Skip(Cursor.GetCount(4) * 4);
			Cursor.Skip(Cursor.GetCount(8) * 8);
			Section.bDisabled = Cursor.Get<uint32_t>() != 0;
			Out.Sections.push_back(Section);
		}
		Cursor.Skip(Cursor.GetCount(2) * 2);
		Cursor.Skip(4);

		Cursor.Skip(2);
		Cursor.Skip(1);
		FBulkArray Indices;
		if (!GetBulkArray(Cursor, Indices) || (Indices.ItemSize != 2 && Indices.ItemSize != 4))
		{
			return false;
		}
		Cursor.Skip(4);
		const uint32_t VertexCount = Cursor.Get<uint32_t>();
		FBulkArray Positions;
		if (!GetBulkArray(Cursor, Positions) || Positions.ItemSize != 12 || Positions.Count != VertexCount)
		{
			return false;
		}
		Cursor.Skip(2);
		Out.TexCoords = Cursor.Get<uint32_t>();
		const uint32_t StreamVertices = Cursor.Get<uint32_t>();
		const bool bFullUVs = Cursor.Get<uint32_t>() != 0;
		const bool bHighTangents = Cursor.Get<uint32_t>() != 0;
		FBulkArray Tangents;
		FBulkArray UVs;
		if (!GetBulkArray(Cursor, Tangents) || !GetBulkArray(Cursor, UVs) || StreamVertices != VertexCount || Out.TexCoords == 0 || Out.TexCoords > 8
			|| Tangents.ItemSize != (bHighTangents ? 16u : 8u) || Tangents.Count != VertexCount
			|| UVs.ItemSize != (bFullUVs ? 8u : 4u) || UVs.Count != VertexCount * Out.TexCoords)
		{
			return false;
		}
		Cursor.Skip(2);
		const bool bVariableInfluences = Cursor.Get<uint32_t>() != 0;
		const uint32_t MaxInfluences = Cursor.Get<uint32_t>();
		Cursor.Skip(4);
		const uint32_t WeightVertices = Cursor.Get<uint32_t>();
		const bool bWideBones = Cursor.Get<uint32_t>() != 0;
		FBulkArray Weights;
		const uint32_t BoneBytes = bWideBones ? 2 : 1;
		if (!GetBulkArray(Cursor, Weights) || bVariableInfluences || WeightVertices != VertexCount || MaxInfluences == 0 || MaxInfluences > 12
			|| static_cast<uint64_t>(Weights.Count) * Weights.ItemSize < static_cast<uint64_t>(VertexCount) * MaxInfluences * (BoneBytes + 1))
		{
			if (bVariableInfluences)
			{
				OutError = "The mesh uses unlimited bone influences, which isn't supported.";
			}
			return false;
		}

		// Colors painted on the model. Many hair materials get their color from these alone.
		FBulkArray Colors;
		FCursor HasColors;
		if (Package.FindProperty(Export, "bHasVertexColors", HasColors) && HasColors.Get<uint8_t>() != 0)
		{
			Cursor.Skip(2 + 4);
			FBulkArray Lookup;
			if (!GetBulkArray(Cursor, Lookup))
			{
				return false;
			}
			Cursor.Skip(2 + 4);
			if (Cursor.Get<uint32_t>() != 0 && (!GetBulkArray(Cursor, Colors) || Colors.ItemSize != 4 || Colors.Count != VertexCount))
			{
				return false;
			}
		}
		Out.bVertexColors = Colors.Data != nullptr;

		Out.Indices.resize(Indices.Count);
		for (uint32_t Index = 0; Index < Indices.Count; ++Index)
		{
			Out.Indices[Index] = static_cast<uint32_t>(LittleEndian(Indices.Data + static_cast<size_t>(Index) * Indices.ItemSize, static_cast<int32_t>(Indices.ItemSize)));
			if (Out.Indices[Index] >= VertexCount)
			{
				return false;
			}
		}

		Out.Vertices.resize(VertexCount);
		FCursor PositionCursor(Positions.Data, static_cast<size_t>(Positions.Count) * 12);
		FCursor TangentCursor(Tangents.Data, static_cast<size_t>(Tangents.Count) * Tangents.ItemSize);
		FCursor UVCursor(UVs.Data, static_cast<size_t>(UVs.Count) * UVs.ItemSize);
		FCursor ColorCursor(Colors.Data, static_cast<size_t>(Colors.Count) * 4);
		for (FVertex& Vertex : Out.Vertices)
		{
			for (float& Value : Vertex.Position) Value = PositionCursor.Get<float>();
			for (uint8_t& Value : Vertex.Color) Value = Out.bVertexColors ? ColorCursor.Get<uint8_t>() : 255;
			float Packed[2][4];
			for (float (&Vector)[4] : Packed)
			{
				for (float& Value : Vector)
				{
					Value = bHighTangents ? TangentCursor.Get<int16_t>() / 32767.f : TangentCursor.Get<int8_t>() / 127.f;
				}
				const float Length = std::sqrt(Vector[0] * Vector[0] + Vector[1] * Vector[1] + Vector[2] * Vector[2]);
				for (int32_t Axis = 0; Axis < 3 && Length > 0.f; ++Axis)
				{
					Vector[Axis] /= Length;
				}
			}
			const float* X = Packed[0];
			const float* Z = Packed[1];
			const float Sign = Z[3] < 0.f ? -1.f : 1.f;
			for (int32_t Axis = 0; Axis < 3; ++Axis)
			{
				Vertex.TangentX[Axis] = X[Axis];
				Vertex.TangentZ[Axis] = Z[Axis];
				const int32_t A = (Axis + 1) % 3;
				const int32_t B = (Axis + 2) % 3;
				Vertex.TangentY[Axis] = (Z[A] * X[B] - Z[B] * X[A]) * Sign;
			}
			for (uint32_t Channel = 0; Channel < 8; ++Channel)
			{
				for (float& Value : Vertex.UVs[Channel])
				{
					Value = Channel >= Out.TexCoords ? 0.f : bFullUVs ? UVCursor.Get<float>() : HalfToFloat(UVCursor.Get<uint16_t>());
				}
			}
		}

		Out.Influences.resize(VertexCount);
		for (const FSection& Section : Out.Sections)
		{
			if (Section.Material >= Out.Materials.size() || static_cast<uint64_t>(Section.FirstVertex) + Section.Vertices > VertexCount
				|| static_cast<uint64_t>(Section.FirstIndex) + static_cast<uint64_t>(Section.Triangles) * 3 > Indices.Count)
			{
				return false;
			}
			for (uint32_t Vertex = Section.FirstVertex; Vertex < Section.FirstVertex + Section.Vertices; ++Vertex)
			{
				const uint8_t* Source = Weights.Data + static_cast<size_t>(Vertex) * MaxInfluences * (BoneBytes + 1);
				std::vector<FInfluence>& Target = Out.Influences[Vertex];
				float Sum = 0.f;
				for (uint32_t Slot = 0; Slot < MaxInfluences; ++Slot)
				{
					const uint8_t Weight = Source[MaxInfluences * BoneBytes + Slot];
					if (Weight == 0)
					{
						continue;
					}
					const size_t Local = static_cast<size_t>(LittleEndian(Source + static_cast<size_t>(Slot) * BoneBytes, static_cast<int32_t>(BoneBytes)));
					if (Local >= Section.BoneMap.size() || Section.BoneMap[Local] >= Out.Bones.size())
					{
						return false;
					}
					FInfluence Influence;
					Influence.Bone = Section.BoneMap[Local];
					Influence.Weight = Weight / 255.f;
					Sum += Influence.Weight;
					Target.push_back(Influence);
				}
				for (FInfluence& Influence : Target)
				{
					Influence.Weight /= Sum;
				}
			}
		}
		if (Cursor.bBad)
		{
			return false;
		}
		OutError.clear();
		return true;
	}

	bool FPack::ReadImage(const FPackage& Package, FImage& Out, std::string& OutError) const
	{
		OutError = "The texture has an unknown layout.";
		const int32_t Main = Package.MainExport();
		if (Main < 0)
		{
			return false;
		}
		const FExport& Export = Package.Exports[static_cast<size_t>(Main)];
		const size_t End = Export.Offset + Export.Size;
		const size_t Start = Package.SkipProperties(Export.Offset, End);
		if (Start == 0)
		{
			return false;
		}
		FCursor Cursor(Package.Data.data(), End, Start);
		if (Cursor.Get<uint32_t>() != 0)
		{
			Cursor.Skip(16);
		}
		Cursor.Skip(4);
		if (Cursor.Get<uint32_t>() != 1)
		{
			return false;
		}
		Out.Format = Package.GetName(Cursor);
		Cursor.Skip(8);
		Cursor.Skip(12);
		Cursor.Skip(Cursor.GetCount(1));
		Cursor.Skip(4);
		const size_t MipCount = Cursor.GetCount(20);
		if (Cursor.bBad || MipCount == 0)
		{
			return false;
		}

		Cursor.Skip(4);
		const uint32_t Flags = Cursor.Get<uint32_t>();
		const bool b64Bit = (Flags & 0x2000) != 0;
		const uint64_t Count = b64Bit ? Cursor.Get<uint64_t>() : Cursor.Get<uint32_t>();
		Cursor.Skip(b64Bit ? 8 : 4);
		const uint64_t Offset = Cursor.Get<uint64_t>();
		FBytes Bulk;
		const uint8_t* Pixels = nullptr;
		if (Flags & 0x101)
		{
			const uint8_t Type = (Flags & 0x800) ? 4 : (Flags & 0x1000) ? 5 : 3;
			if (!ReadBulk(Package, Type, Bulk) || Offset > Bulk.size() || Count > Bulk.size() - Offset)
			{
				OutError = "The texture's pixels are missing from the mod.";
				return false;
			}
			Pixels = Bulk.data() + Offset;
		}
		else
		{
			Pixels = Cursor.Take(static_cast<size_t>(Count));
		}
		Out.Width = Cursor.Get<int32_t>();
		Out.Height = Cursor.Get<int32_t>();
		if (Cursor.bBad || Out.Width <= 0 || Out.Height <= 0 || Out.Width > 16384 || Out.Height > 16384)
		{
			return false;
		}
		if (!DecodeImage(Out.Format, Pixels, static_cast<size_t>(Count), Out.Width, Out.Height, Out.BGRA))
		{
			OutError = "Texture format " + Out.Format + " isn't supported.";
			return false;
		}
		OutError.clear();
		return true;
	}
}
