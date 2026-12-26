#include "PakAdd.h"

#include <algorithm>
#include <cstring>
#include <map>
#include <set>

namespace PakAdd
{
namespace Detail
{
	const uint32_t NoIndex = 0xffffffffu;
	const uint64_t HashAlgorithm = 0xC1640000ull;
	const char TocMagic[] = "-==--==--==--==-";
	const char FileMagic[] = "AEWORIG1";
	const uint8_t HeaderChunk = 10;
	const size_t MetaSize = 33;
	const size_t EntrySize = 32;

	struct FReader
	{
		const uint8_t* Data;
		size_t Size;
		size_t Pos;
		bool bBad;

		FReader(const FBytes& In, size_t InPos = 0) : Data(In.data()), Size(In.size()), Pos(InPos), bBad(InPos > In.size()) {}

		const uint8_t* Take(uint64_t Count)
		{
			if (bBad || Count > Size - Pos)
			{
				bBad = true;
				return nullptr;
			}
			const uint8_t* Result = Data + Pos;
			Pos += static_cast<size_t>(Count);
			return Result;
		}

		template <typename T>
		T Get()
		{
			T Value = T();
			if (const uint8_t* Source = Take(sizeof(T)))
			{
				std::memcpy(&Value, Source, sizeof(T));
			}
			return Value;
		}

		uint32_t Count(size_t ItemSize)
		{
			const uint32_t Value = Get<uint32_t>();
			if (bBad || Value > (Size - Pos) / ItemSize)
			{
				bBad = true;
				return 0;
			}
			return Value;
		}

		std::string Bytes(uint64_t Count)
		{
			const uint8_t* Source = Take(Count);
			return Source ? std::string(reinterpret_cast<const char*>(Source), static_cast<size_t>(Count)) : std::string();
		}
	};

	template <typename T>
	void Put(FBytes& Out, T Value)
	{
		const size_t At = Out.size();
		Out.resize(At + sizeof(T));
		std::memcpy(Out.data() + At, &Value, sizeof(T));
	}

	void PutBytes(FBytes& Out, const void* Data, size_t Size)
	{
		const uint8_t* Source = static_cast<const uint8_t*>(Data);
		Out.insert(Out.end(), Source, Source + Size);
	}

	void PutBytes(FBytes& Out, const std::string& Text)
	{
		PutBytes(Out, Text.data(), Text.size());
	}

	uint64_t IdOfChunk(const std::string& Chunk)
	{
		uint64_t Id = 0;
		std::memcpy(&Id, Chunk.data(), 8);
		return Id;
	}

	uint8_t TypeOfChunk(const std::string& Chunk)
	{
		return static_cast<uint8_t>(Chunk[11]);
	}

	struct FEntry
	{
		uint64_t Size = 0;
		int32_t Exports = 0;
		int32_t Bundles = 0;
		uint32_t LoadOrder = 0;
		uint32_t Unused = 0;
		std::vector<uint64_t> Imports;
	};

	struct FHeader
	{
		uint64_t Container = 0;
		std::map<uint64_t, FEntry> Entries;

		bool Read(const FBytes& Data)
		{
			FReader In(Data);
			Container = In.Get<uint64_t>();
			const uint32_t Packages = In.Get<uint32_t>();
			const uint32_t Names = In.Get<uint32_t>();
			const uint32_t Hashes = In.Get<uint32_t>();
			const uint64_t Algorithm = In.Get<uint64_t>();
			const uint32_t Ids = In.Count(8);
			if (In.bBad || Names != 0 || Hashes != 8 || Algorithm != HashAlgorithm || Ids != Packages)
			{
				return false;
			}
			std::vector<uint64_t> Order(Ids);
			for (uint64_t& Id : Order)
			{
				Id = In.Get<uint64_t>();
			}
			const uint32_t StoreSize = In.Count(1);
			const size_t Base = In.Pos;
			if (In.bBad || StoreSize < uint64_t(Ids) * EntrySize)
			{
				return false;
			}
			for (uint32_t Index = 0; Index < Ids; ++Index)
			{
				FReader Item(Data, Base + Index * EntrySize);
				FEntry Entry;
				Entry.Size = Item.Get<uint64_t>();
				Entry.Exports = Item.Get<int32_t>();
				Entry.Bundles = Item.Get<int32_t>();
				Entry.LoadOrder = Item.Get<uint32_t>();
				Entry.Unused = Item.Get<uint32_t>();
				const size_t ImportsAt = Item.Pos;
				const uint32_t Count = Item.Get<uint32_t>();
				const uint32_t Offset = Item.Get<uint32_t>();
				if (Count > 0)
				{
					const uint64_t First = uint64_t(ImportsAt) + Offset;
					if (First + uint64_t(Count) * 8 > uint64_t(Base) + StoreSize)
					{
						return false;
					}
					FReader Links(Data, static_cast<size_t>(First));
					for (uint32_t Link = 0; Link < Count; ++Link)
					{
						Entry.Imports.push_back(Links.Get<uint64_t>());
					}
				}
				Entries[Order[Index]] = Entry;
			}
			// Localized packages and redirects follow. Mods have none.
			for (size_t At = Base + StoreSize; At < Data.size(); ++At)
			{
				if (Data[At] != 0)
				{
					return false;
				}
			}
			return Entries.size() == Ids;
		}

		void Write(FBytes& Out) const
		{
			const uint32_t Count = static_cast<uint32_t>(Entries.size());
			Put<uint64_t>(Out, Container);
			Put<uint32_t>(Out, Count);
			Put<uint32_t>(Out, 0);
			Put<uint32_t>(Out, 8);
			Put<uint64_t>(Out, HashAlgorithm);
			Put<uint32_t>(Out, Count);
			for (const auto& Pair : Entries)
			{
				Put<uint64_t>(Out, Pair.first);
			}
			FBytes Fixed;
			FBytes Links;
			for (const auto& Pair : Entries)
			{
				const FEntry& Entry = Pair.second;
				Put<uint64_t>(Fixed, Entry.Size);
				Put<int32_t>(Fixed, Entry.Exports);
				Put<int32_t>(Fixed, Entry.Bundles);
				Put<uint32_t>(Fixed, Entry.LoadOrder);
				Put<uint32_t>(Fixed, Entry.Unused);
				const size_t Offset = Count * EntrySize + Links.size() - Fixed.size();
				Put<uint32_t>(Fixed, static_cast<uint32_t>(Entry.Imports.size()));
				Put<uint32_t>(Fixed, Entry.Imports.empty() ? 0 : static_cast<uint32_t>(Offset));
				for (const uint64_t Import : Entry.Imports)
				{
					Put<uint64_t>(Links, Import);
				}
			}
			Put<uint32_t>(Out, static_cast<uint32_t>(Fixed.size() + Links.size()));
			PutBytes(Out, Fixed.data(), Fixed.size());
			PutBytes(Out, Links.data(), Links.size());
			Put<uint32_t>(Out, 0);
			Put<uint32_t>(Out, 0);
			Out.resize((Out.size() + 15) / 16 * 16, 0);
		}
	};

	// Text as it is in the file: its length and its bytes, so that nothing has to be converted.
	struct FIndex
	{
		std::string Mount;
		std::map<uint32_t, std::string> Files;		// by chunk index

		static bool ReadText(FReader& In, std::string& Out)
		{
			const int32_t Length = In.Get<int32_t>();
			if (Length >= 0)
			{
				Out = In.Bytes(static_cast<uint64_t>(Length));
				if (!Out.empty() && Out.back() == 0)
				{
					Out.pop_back();
				}
				return !In.bBad;
			}
			const std::string Wide = In.Bytes(static_cast<uint64_t>(-static_cast<int64_t>(Length)) * 2);
			Out.clear();
			for (size_t At = 0; At + 3 < Wide.size(); At += 2)
			{
				uint32_t Code = static_cast<uint8_t>(Wide[At]) | static_cast<uint8_t>(Wide[At + 1]) << 8;
				if (Code >= 0xd800 && Code < 0xdc00 && At + 5 < Wide.size())
				{
					const uint32_t Low = static_cast<uint8_t>(Wide[At + 2]) | static_cast<uint8_t>(Wide[At + 3]) << 8;
					Code = 0x10000 + ((Code - 0xd800) << 10) + (Low - 0xdc00);
					At += 2;
				}
				if (Code < 0x80)
				{
					Out += static_cast<char>(Code);
				}
				else if (Code < 0x800)
				{
					Out += static_cast<char>(0xc0 | Code >> 6);
					Out += static_cast<char>(0x80 | (Code & 63));
				}
				else if (Code < 0x10000)
				{
					Out += static_cast<char>(0xe0 | Code >> 12);
					Out += static_cast<char>(0x80 | (Code >> 6 & 63));
					Out += static_cast<char>(0x80 | (Code & 63));
				}
				else
				{
					Out += static_cast<char>(0xf0 | Code >> 18);
					Out += static_cast<char>(0x80 | (Code >> 12 & 63));
					Out += static_cast<char>(0x80 | (Code >> 6 & 63));
					Out += static_cast<char>(0x80 | (Code & 63));
				}
			}
			return !In.bBad;
		}

		static void WriteText(FBytes& Out, const std::string& Text)
		{
			const bool bPlain = std::all_of(Text.begin(), Text.end(), [](char Char) { return static_cast<uint8_t>(Char) < 0x80; });
			if (bPlain)
			{
				Put<int32_t>(Out, static_cast<int32_t>(Text.size() + 1));
				PutBytes(Out, Text);
				Out.push_back(0);
				return;
			}
			std::vector<uint16_t> Wide;
			for (size_t At = 0; At < Text.size();)
			{
				const uint8_t Lead = static_cast<uint8_t>(Text[At]);
				const size_t Count = Lead < 0x80 ? 1 : Lead < 0xe0 ? 2 : Lead < 0xf0 ? 3 : 4;
				uint32_t Code = Count == 1 ? Lead : Lead & (0xff >> (Count + 1));
				for (size_t Next = 1; Next < Count && At + Next < Text.size(); ++Next)
				{
					Code = Code << 6 | (static_cast<uint8_t>(Text[At + Next]) & 63);
				}
				if (Code >= 0x10000)
				{
					Wide.push_back(static_cast<uint16_t>(0xd800 + ((Code - 0x10000) >> 10)));
					Wide.push_back(static_cast<uint16_t>(0xdc00 + ((Code - 0x10000) & 0x3ff)));
				}
				else
				{
					Wide.push_back(static_cast<uint16_t>(Code));
				}
				At += Count;
			}
			Wide.push_back(0);
			Put<int32_t>(Out, -static_cast<int32_t>(Wide.size()));
			PutBytes(Out, Wide.data(), Wide.size() * 2);
		}

		bool Read(const FBytes& Data)
		{
			struct FFolder { uint32_t Name, Child, Next, File; };
			struct FFile { uint32_t Name, Next, Chunk; };
			FReader In(Data);
			if (!ReadText(In, Mount))
			{
				return false;
			}
			std::vector<FFolder> Folders(In.Count(sizeof(FFolder)));
			for (FFolder& Folder : Folders)
			{
				Folder = In.Get<FFolder>();
			}
			std::vector<FFile> Entries(In.Count(sizeof(FFile)));
			for (FFile& File : Entries)
			{
				File = In.Get<FFile>();
			}
			std::vector<std::string> Names(In.Count(4));
			for (std::string& Name : Names)
			{
				if (!ReadText(In, Name))
				{
					return false;
				}
			}
			if (In.bBad || Folders.empty())
			{
				return false;
			}
			std::vector<std::pair<uint32_t, std::string>> Todo(1, std::make_pair(0u, std::string()));
			size_t Visited = 0;
			while (!Todo.empty())
			{
				const std::pair<uint32_t, std::string> Current = Todo.back();
				Todo.pop_back();
				if (Current.first >= Folders.size() || ++Visited > Folders.size())
				{
					return false;
				}
				const FFolder& Folder = Folders[Current.first];
				std::string Path = Current.second;
				if (Folder.Name != NoIndex)
				{
					if (Folder.Name >= Names.size())
					{
						return false;
					}
					Path += Names[Folder.Name] + "/";
				}
				size_t Steps = 0;
				for (uint32_t File = Folder.File; File != NoIndex; File = Entries[File].Next)
				{
					if (File >= Entries.size() || Entries[File].Name >= Names.size() || ++Steps > Entries.size())
					{
						return false;
					}
					Files[Entries[File].Chunk] = Path + Names[Entries[File].Name];
				}
				Steps = 0;
				for (uint32_t Child = Folder.Child; Child != NoIndex; Child = Folders[Child].Next)
				{
					if (Child >= Folders.size() || ++Steps > Folders.size())
					{
						return false;
					}
					Todo.push_back(std::make_pair(Child, Path));
				}
			}
			return Files.size() == Entries.size();
		}

		// Moves the mount point up until the file is under it.
		void Include(const std::string& FullPath)
		{
			std::string NewMount = Mount;
			while (!NewMount.empty() && FullPath.compare(0, NewMount.size(), NewMount) != 0)
			{
				const size_t Slash = NewMount.size() < 2 ? std::string::npos : NewMount.rfind('/', NewMount.size() - 2);
				NewMount.resize(Slash == std::string::npos ? 0 : Slash + 1);
			}
			const std::string Moved = Mount.substr(NewMount.size());
			for (auto& Pair : Files)
			{
				Pair.second = Moved + Pair.second;
			}
			Mount = NewMount;
		}

		void Write(FBytes& Out) const
		{
			std::vector<std::string> Names;
			std::map<std::string, uint32_t> NameIds;
			const auto NameId = [&Names, &NameIds](const std::string& Name)
			{
				const auto Added = NameIds.insert(std::make_pair(Name, static_cast<uint32_t>(Names.size())));
				if (Added.second)
				{
					Names.push_back(Name);
				}
				return Added.first->second;
			};
			std::vector<std::vector<uint32_t>> Folders(1, std::vector<uint32_t>(4, NoIndex));
			std::vector<std::vector<uint32_t>> Entries;
			std::map<std::pair<uint32_t, std::string>, uint32_t> Children;
			for (const auto& Pair : Files)
			{
				uint32_t Folder = 0;
				size_t At = 0;
				for (size_t Slash = Pair.second.find('/'); Slash != std::string::npos; Slash = Pair.second.find('/', At))
				{
					const std::string Name = Pair.second.substr(At, Slash - At);
					const auto Added = Children.insert(std::make_pair(std::make_pair(Folder, Name), static_cast<uint32_t>(Folders.size())));
					if (Added.second)
					{
						const std::vector<uint32_t> New = { NameId(Name), NoIndex, Folders[Folder][1], NoIndex };
						Folders.push_back(New);
						Folders[Folder][1] = Added.first->second;
					}
					Folder = Added.first->second;
					At = Slash + 1;
				}
				const std::vector<uint32_t> File = { NameId(Pair.second.substr(At)), Folders[Folder][3], Pair.first };
				Folders[Folder][3] = static_cast<uint32_t>(Entries.size());
				Entries.push_back(File);
			}
			WriteText(Out, Mount);
			for (const auto* List : { &Folders, &Entries })
			{
				Put<uint32_t>(Out, static_cast<uint32_t>(List->size()));
				for (const std::vector<uint32_t>& Item : *List)
				{
					PutBytes(Out, Item.data(), Item.size() * 4);
				}
			}
			Put<uint32_t>(Out, static_cast<uint32_t>(Names.size()));
			for (const std::string& Name : Names)
			{
				WriteText(Out, Name);
			}
		}
	};

	uint64_t BigEndian(const uint8_t* Data)
	{
		uint64_t Value = 0;
		for (int Index = 0; Index < 5; ++Index)
		{
			Value = Value << 8 | Data[Index];
		}
		return Value;
	}

	uint64_t LittleEndian(const uint8_t* Data, int Count)
	{
		uint64_t Value = 0;
		for (int Index = Count - 1; Index >= 0; --Index)
		{
			Value = Value << 8 | Data[Index];
		}
		return Value;
	}

	struct FToc
	{
		FBytes Head;
		uint32_t BlockSize = 0;
		uint32_t MethodCount = 0;
		uint32_t MethodLength = 0;
		std::vector<std::string> Ids;
		std::vector<std::pair<uint64_t, uint64_t>> Spans;
		std::vector<std::string> Blocks;
		std::string Methods;
		std::vector<std::string> Metas;
		FIndex Index;

		bool Read(const FBytes& Data, std::string& OutError)
		{
			FReader In(Data);
			if (In.Bytes(16) != TocMagic || In.Get<uint8_t>() != 3)
			{
				OutError = "not a UE 4.27 container";
				return false;
			}
			In.Pos = 20;
			const uint32_t HeadSize = In.Get<uint32_t>();
			const uint32_t Chunks = In.Get<uint32_t>();
			const uint32_t BlockCount = In.Get<uint32_t>();
			const uint32_t BlockEntry = In.Get<uint32_t>();
			MethodCount = In.Get<uint32_t>();
			MethodLength = In.Get<uint32_t>();
			BlockSize = In.Get<uint32_t>();
			const uint32_t IndexSize = In.Get<uint32_t>();
			const uint32_t Partitions = In.Get<uint32_t>();
			if (In.bBad || HeadSize != 144 || HeadSize > Data.size() || BlockEntry != 12 || BlockSize == 0 || BlockSize > 0xffffff)
			{
				OutError = "its table of contents isn't understood";
				return false;
			}
			if (Data[80] & 6)
			{
				OutError = "it is encrypted or signed";
				return false;
			}
			if (Partitions > 1)
			{
				OutError = "it is split into several .ucas files";
				return false;
			}
			const uint64_t Expected = HeadSize + uint64_t(Chunks) * (12 + 10 + MetaSize) + uint64_t(BlockCount) * 12 + uint64_t(MethodCount) * MethodLength + IndexSize;
			if (Expected != Data.size() || IndexSize == 0)
			{
				OutError = "its table of contents isn't understood";
				return false;
			}
			Head.assign(Data.begin(), Data.begin() + HeadSize);
			In.Pos = HeadSize;
			for (uint32_t Chunk = 0; Chunk < Chunks; ++Chunk)
			{
				Ids.push_back(In.Bytes(12));
			}
			for (uint32_t Chunk = 0; Chunk < Chunks; ++Chunk)
			{
				const uint8_t* Span = In.Take(10);
				Spans.push_back(std::make_pair(BigEndian(Span), BigEndian(Span + 5)));
			}
			for (uint32_t Block = 0; Block < BlockCount; ++Block)
			{
				Blocks.push_back(In.Bytes(12));
			}
			Methods = In.Bytes(uint64_t(MethodCount) * MethodLength);
			const std::string IndexBytes = In.Bytes(IndexSize);
			for (uint32_t Chunk = 0; Chunk < Chunks; ++Chunk)
			{
				Metas.push_back(In.Bytes(MetaSize));
			}
			if (In.bBad || !Index.Read(FBytes(IndexBytes.begin(), IndexBytes.end())))
			{
				OutError = "its list of files isn't understood";
				return false;
			}
			return true;
		}

		void Write(FBytes& Out) const
		{
			FBytes IndexBytes;
			Index.Write(IndexBytes);
			Out = Head;
			const uint32_t Chunks = static_cast<uint32_t>(Ids.size());
			const uint32_t BlockCount = static_cast<uint32_t>(Blocks.size());
			const uint32_t IndexSize = static_cast<uint32_t>(IndexBytes.size());
			std::memcpy(Out.data() + 24, &Chunks, 4);
			std::memcpy(Out.data() + 28, &BlockCount, 4);
			std::memcpy(Out.data() + 48, &IndexSize, 4);
			for (const std::string& Id : Ids)
			{
				PutBytes(Out, Id);
			}
			for (const std::pair<uint64_t, uint64_t>& Span : Spans)
			{
				for (const uint64_t Value : { Span.first, Span.second })
				{
					for (int Shift = 32; Shift >= 0; Shift -= 8)
					{
						Out.push_back(static_cast<uint8_t>(Value >> Shift));
					}
				}
			}
			for (const std::string& Block : Blocks)
			{
				PutBytes(Out, Block);
			}
			PutBytes(Out, Methods);
			PutBytes(Out, IndexBytes.data(), IndexBytes.size());
			for (const std::string& Meta : Metas)
			{
				PutBytes(Out, Meta);
			}
		}

		// The blocks of a chunk: false when they are out of range. bOutPlain: none is compressed.
		bool BlocksOf(size_t Chunk, size_t& OutFirst, size_t& OutCount, bool& bOutPlain) const
		{
			const std::pair<uint64_t, uint64_t>& Span = Spans[Chunk];
			if (Span.first % BlockSize != 0)
			{
				return false;
			}
			OutFirst = static_cast<size_t>(Span.first / BlockSize);
			OutCount = static_cast<size_t>((Span.second + BlockSize - 1) / BlockSize);
			if (OutFirst + OutCount > Blocks.size())
			{
				return false;
			}
			bOutPlain = true;
			for (size_t Block = OutFirst; Block < OutFirst + OutCount; ++Block)
			{
				bOutPlain &= Blocks[Block][11] == 0;
			}
			return true;
		}
	};
}
}

namespace PakAdd
{
	using namespace Detail;

	std::string ToHex(const std::string& Bytes)
	{
		static const char Digits[] = "0123456789abcdef";
		std::string Out;
		for (const char Char : Bytes)
		{
			Out += Digits[static_cast<uint8_t>(Char) >> 4];
			Out += Digits[static_cast<uint8_t>(Char) & 15];
		}
		return Out;
	}

	bool FromHex(const std::string& Hex, std::string& Out)
	{
		Out.clear();
		if (Hex.size() % 2)
		{
			return false;
		}
		int Value = 0;
		for (size_t Index = 0; Index < Hex.size(); ++Index)
		{
			const char Char = Hex[Index];
			const int Digit = Char >= '0' && Char <= '9' ? Char - '0' : Char >= 'a' && Char <= 'f' ? Char - 'a' + 10 : Char >= 'A' && Char <= 'F' ? Char - 'A' + 10 : -1;
			if (Digit < 0)
			{
				return false;
			}
			Value = Value * 16 + Digit;
			if (Index % 2)
			{
				Out += static_cast<char>(Value);
				Value = 0;
			}
		}
		return true;
	}

	bool FindEntry(const FBytes& Header, uint64_t Id, FPackage& Out, std::string& OutError)
	{
		FHeader Parsed;
		if (!Parsed.Read(Header))
		{
			OutError = "the mod's container header isn't understood";
			return false;
		}
		const auto Found = Parsed.Entries.find(Id);
		if (Found == Parsed.Entries.end())
		{
			OutError = "the mod's container header doesn't list it";
			return false;
		}
		Out.Id = Id;
		Out.Size = Found->second.Size;
		Out.Exports = Found->second.Exports;
		Out.Bundles = Found->second.Bundles;
		Out.LoadOrder = Found->second.LoadOrder;
		Out.Imports = Found->second.Imports;
		return true;
	}

	void Save(const FPackage& Package, FBytes& Out)
	{
		PutBytes(Out, FileMagic, 8);
		Put<uint32_t>(Out, static_cast<uint32_t>(Package.Name.size()));
		PutBytes(Out, Package.Name);
		Put<uint64_t>(Out, Package.Id);
		Put<uint64_t>(Out, Package.Size);
		Put<int32_t>(Out, Package.Exports);
		Put<int32_t>(Out, Package.Bundles);
		Put<uint32_t>(Out, Package.LoadOrder);
		Put<uint32_t>(Out, static_cast<uint32_t>(Package.Imports.size()));
		for (const uint64_t Import : Package.Imports)
		{
			Put<uint64_t>(Out, Import);
		}
		Put<uint32_t>(Out, static_cast<uint32_t>(Package.Chunks.size()));
		for (const FChunk& Chunk : Package.Chunks)
		{
			PutBytes(Out, Chunk.Id);
			Put<uint32_t>(Out, static_cast<uint32_t>(Chunk.Data.size()));
			PutBytes(Out, Chunk.Data.data(), Chunk.Data.size());
		}
	}

	bool Load(const FBytes& Data, FPackage& Out)
	{
		FReader In(Data);
		if (In.Bytes(8) != FileMagic)
		{
			return false;
		}
		Out.Name = In.Bytes(In.Count(1));
		Out.Id = In.Get<uint64_t>();
		Out.Size = In.Get<uint64_t>();
		Out.Exports = In.Get<int32_t>();
		Out.Bundles = In.Get<int32_t>();
		Out.LoadOrder = In.Get<uint32_t>();
		Out.Imports.resize(In.Count(8));
		for (uint64_t& Import : Out.Imports)
		{
			Import = In.Get<uint64_t>();
		}
		Out.Chunks.resize(In.Count(16));
		bool bHasPackage = false;
		for (FChunk& Chunk : Out.Chunks)
		{
			Chunk.Id = In.Bytes(12);
			const std::string Bytes = In.Bytes(In.Count(1));
			if (In.bBad || IdOfChunk(Chunk.Id) != Out.Id)
			{
				return false;
			}
			Chunk.Data.assign(Bytes.begin(), Bytes.end());
			bHasPackage |= TypeOfChunk(Chunk.Id) == 2;
		}
		return !In.bBad && In.Pos == In.Size && bHasPackage && Out.Name.compare(0, 6, "/Game/") == 0;
	}

	bool Rename(FPackage& Package, const std::string& NewName, uint64_t NewId, FHashFunc Hash, std::string& OutError)
	{
		const std::string OldName = Package.Name;
		if (NewName == OldName)
		{
			return true;
		}
		const size_t OldSlash = OldName.rfind('/');
		const size_t NewSlash = NewName.rfind('/');
		if (OldSlash == std::string::npos || NewSlash == std::string::npos || OldName.substr(OldSlash) != NewName.substr(NewSlash))
		{
			OutError = "it has to keep the name " + OldName.substr(OldSlash == std::string::npos ? 0 : OldSlash + 1);
			return false;
		}
		if (!std::all_of(NewName.begin(), NewName.end(), [](char Char) { return static_cast<uint8_t>(Char) < 0x80; }))
		{
			OutError = "its folder has letters that can't be used";
			return false;
		}
		const auto Lower = [](std::string Text)
		{
			for (char& Char : Text)
			{
				Char = Char >= 'A' && Char <= 'Z' ? static_cast<char>(Char + 32) : Char;
			}
			return Text;
		};
		const auto NameHash = [&Lower, Hash](const std::string& Text)
		{
			const std::string Small = Lower(Text);
			return Hash(Small.data(), static_cast<uint32_t>(Small.size()));
		};
		const auto PathHash = [&Lower, Hash](const std::string& Path)
		{
			std::string Wide;
			for (const char Char : Lower(Path))
			{
				Wide += Char == '.' || Char == ':' ? '/' : Char;
				Wide += '\0';
			}
			return (Hash(Wide.data(), static_cast<uint32_t>(Wide.size())) & ~(3ull << 62)) | 2ull << 62;
		};

		OutError = "its file isn't understood";
		FChunk* Main = nullptr;
		for (FChunk& Chunk : Package.Chunks)
		{
			Main = TypeOfChunk(Chunk.Id) == 2 ? &Chunk : Main;
		}
		if (!Main || Main->Data.size() < 64)
		{
			return false;
		}
		const FBytes& Old = Main->Data;
		uint32_t Summary[16];
		std::memcpy(Summary, Old.data(), sizeof(Summary));
		enum { NameIndex = 0, NameNumber = 1, SourceIndex = 2, SourceNumber = 3, NamesOffset = 6, NamesSize = 7, HashesOffset = 8, HashesSize = 9, ImportOffset = 10, ExportOffset = 11, BundleOffset = 12, GraphOffset = 13 };
		if (Summary[NameIndex] != Summary[SourceIndex] || Summary[NameNumber] != Summary[SourceNumber] || Summary[NamesOffset] != 64
			|| Summary[HashesOffset] != (64 + uint64_t(Summary[NamesSize]) + 7) / 8 * 8 || Summary[ImportOffset] != uint64_t(Summary[HashesOffset]) + Summary[HashesSize]
			|| Summary[ExportOffset] < Summary[ImportOffset] || Summary[BundleOffset] < Summary[ExportOffset] || Summary[GraphOffset] < Summary[BundleOffset] || Summary[GraphOffset] > Old.size())
		{
			return false;
		}

		struct FNameText
		{
			std::string Text;
			bool bWide = false;
		};
		std::vector<FNameText> Names;
		FReader In(Old, 64);
		const size_t NamesEnd = 64 + static_cast<size_t>(Summary[NamesSize]);
		while (!In.bBad && In.Pos < NamesEnd)
		{
			FNameText Name;
			const uint8_t High = In.Get<uint8_t>();
			const uint8_t Low = In.Get<uint8_t>();
			const size_t Length = static_cast<size_t>((High & 0x7f) << 8 | Low);
			Name.bWide = (High & 0x80) != 0;
			if (Name.bWide)
			{
				In.Take(In.Pos & 1);
			}
			Name.Text = In.Bytes(Name.bWide ? Length * 2 : Length);
			Names.push_back(Name);
		}
		const uint32_t PathIndex = Summary[NameIndex] & 0x3fffffffu;
		if (In.bBad || In.Pos != NamesEnd || Summary[HashesSize] != 8 + Names.size() * 8 || PathIndex >= Names.size() || Names[PathIndex].bWide)
		{
			return false;
		}
		const auto FullName = [&Names](uint32_t Index, uint32_t Number)
		{
			Index &= 0x3fffffffu;
			return Index < Names.size() ? Names[Index].Text + (Number ? "_" + std::to_string(Number - 1) : std::string()) : std::string();
		};
		if (FullName(Summary[NameIndex], Summary[NameNumber]) != OldName)
		{
			return false;
		}

		// The objects other packages can link to are found by the hash of their path.
		const size_t ExportSize = 72;
		const size_t ExportCount = (Summary[BundleOffset] - Summary[ExportOffset]) / ExportSize;
		FBytes Rest(Old.begin() + Summary[HashesOffset] + Summary[HashesSize], Old.end());
		const size_t ExportsAt = Summary[ExportOffset] - Summary[ImportOffset];
		for (size_t Export = 0; Export < ExportCount; ++Export)
		{
			std::string Path;
			size_t Current = Export;
			for (size_t Depth = 0;; ++Depth)
			{
				FReader Entry(Rest, ExportsAt + Current * ExportSize + 16);
				const uint32_t Index = Entry.Get<uint32_t>();
				const uint32_t Number = Entry.Get<uint32_t>();
				const uint64_t Outer = Entry.Get<uint64_t>();
				Path = "/" + FullName(Index, Number) + Path;
				if (Outer == ~0ull)
				{
					break;
				}
				if (Outer >= ExportCount || Depth > ExportCount)
				{
					return false;
				}
				Current = static_cast<size_t>(Outer);
			}
			const size_t LinkAt = ExportsAt + Export * ExportSize + 56;
			uint64_t Link = 0;
			std::memcpy(&Link, Rest.data() + LinkAt, 8);
			if (Link == ~0ull)
			{
				continue;
			}
			if (Link != PathHash(OldName + Path))
			{
				return false;
			}
			Link = PathHash(NewName + Path);
			std::memcpy(Rest.data() + LinkAt, &Link, 8);
		}

		const std::string Suffix = Summary[NameNumber] ? "_" + std::to_string(Summary[NameNumber] - 1) : std::string();
		uint64_t OldHash = 0;
		const size_t HashAt = 8 + size_t(PathIndex) * 8;
		FBytes Hashes(Old.begin() + Summary[HashesOffset], Old.begin() + Summary[HashesOffset] + Summary[HashesSize]);
		std::memcpy(&OldHash, Hashes.data() + HashAt, 8);
		if (OldHash != NameHash(Names[PathIndex].Text))
		{
			return false;
		}
		Names[PathIndex].Text = NewName.substr(0, NewName.size() - Suffix.size());
		const uint64_t NewHash = NameHash(Names[PathIndex].Text);
		std::memcpy(Hashes.data() + HashAt, &NewHash, 8);

		FBytes New(64, 0);
		for (const FNameText& Name : Names)
		{
			const size_t Length = Name.bWide ? Name.Text.size() / 2 : Name.Text.size();
			New.push_back(static_cast<uint8_t>((Name.bWide ? 0x80 : 0) | Length >> 8));
			New.push_back(static_cast<uint8_t>(Length & 0xff));
			if (Name.bWide && New.size() % 2)
			{
				New.push_back(0);
			}
			PutBytes(New, Name.Text);
		}
		Summary[NamesSize] = static_cast<uint32_t>(New.size() - 64);
		New.resize((New.size() + 7) / 8 * 8, 0);
		const uint32_t Moved = static_cast<uint32_t>(New.size()) - Summary[HashesOffset];
		for (const int Offset : { HashesOffset, ImportOffset, ExportOffset, BundleOffset, GraphOffset })
		{
			Summary[Offset] += Moved;
		}
		std::memcpy(New.data(), Summary, sizeof(Summary));
		PutBytes(New, Hashes.data(), Hashes.size());
		PutBytes(New, Rest.data(), Rest.size());

		Package.Size += New.size();
		Package.Size -= Old.size();
		Main->Data = New;
		Package.Name = NewName;
		Package.Id = NewId;
		for (FChunk& Chunk : Package.Chunks)
		{
			std::memcpy(&Chunk.Id[0], &NewId, 8);
		}
		OutError.clear();
		return true;
	}

	bool Add(const FContainer& Container, const FFindFunc& Find, FBytes& OutToc, FBytes& OutData, std::vector<std::string>& OutAdded, std::string& OutError)
	{
		OutToc.clear();
		OutData.clear();
		OutAdded.clear();

		FToc Toc;
		if (!Toc.Read(Container.Toc, OutError))
		{
			return false;
		}
		size_t HeaderIndex = Toc.Ids.size();
		for (size_t Chunk = 0; Chunk < Toc.Ids.size(); ++Chunk)
		{
			if (TypeOfChunk(Toc.Ids[Chunk]) == HeaderChunk)
			{
				HeaderIndex = Chunk;
			}
		}
		size_t First = 0;
		size_t Count = 0;
		bool bPlain = false;
		if (HeaderIndex == Toc.Ids.size() || !Toc.BlocksOf(HeaderIndex, First, Count, bPlain))
		{
			OutError = "it has no container header";
			return false;
		}

		FBytes HeaderBytes;
		if (bPlain)
		{
			for (size_t Block = First; Block < First + Count; ++Block)
			{
				const uint8_t* Entry = reinterpret_cast<const uint8_t*>(Toc.Blocks[Block].data());
				FBytes Part;
				if (!Container.ReadData(LittleEndian(Entry, 5), static_cast<uint32_t>(LittleEndian(Entry + 8, 3)), Part))
				{
					OutError = "its .ucas file couldn't be read";
					return false;
				}
				HeaderBytes.insert(HeaderBytes.end(), Part.begin(), Part.end());
			}
		}
		else if (!Container.Unpack(ToHex(Toc.Ids[HeaderIndex]), HeaderBytes))
		{
			OutError = "retoc couldn't unpack its header";
			return false;
		}
		FHeader Header;
		if (HeaderBytes.size() < Toc.Spans[HeaderIndex].second || !Header.Read(HeaderBytes))
		{
			OutError = "its header isn't understood";
			return false;
		}

		// What is linked, and what those link to in turn.
		std::vector<uint64_t> Links;
		for (const auto& Pair : Header.Entries)
		{
			Links.push_back(Pair.first);
			Links.insert(Links.end(), Pair.second.Imports.begin(), Pair.second.Imports.end());
		}
		std::vector<FPackage> Wanted;
		std::set<uint64_t> Seen;
		while (!Links.empty())
		{
			const uint64_t Id = Links.back();
			Links.pop_back();
			FPackage Package;
			if (!Seen.insert(Id).second || !Find(Id, Package))
			{
				continue;
			}
			if (Package.Id != Id)
			{
				OutError = Package.Name + " doesn't fit its path";
				return false;
			}
			FEntry Entry;
			Entry.Size = Package.Size;
			Entry.Exports = Package.Exports;
			Entry.Bundles = Package.Bundles;
			Entry.LoadOrder = Package.LoadOrder;
			Entry.Imports = Package.Imports;
			Header.Entries[Id] = Entry;
			Links.insert(Links.end(), Package.Imports.begin(), Package.Imports.end());
			Wanted.push_back(Package);
		}
		if (Wanted.empty())
		{
			return true;
		}

		const auto Append = [&Toc, &OutData, &Container](const FBytes& Data)
		{
			const auto Align = [&OutData, &Container]()
			{
				OutData.resize(OutData.size() + static_cast<size_t>((16 - (Container.DataSize + OutData.size()) % 16) % 16), 0);
			};
			const uint64_t Offset = uint64_t(Toc.Blocks.size()) * Toc.BlockSize;
			for (size_t At = 0; At < Data.size(); At += Toc.BlockSize)
			{
				Align();
				const uint64_t Position = Container.DataSize + OutData.size();
				const size_t Size = std::min<size_t>(Toc.BlockSize, Data.size() - At);
				std::string Block;
				for (int Shift = 0; Shift < 40; Shift += 8)
				{
					Block += static_cast<char>(Position >> Shift);
				}
				for (int Twice = 0; Twice < 2; ++Twice)
				{
					for (int Shift = 0; Shift < 24; Shift += 8)
					{
						Block += static_cast<char>(Size >> Shift);
					}
				}
				Block += '\0';
				Toc.Blocks.push_back(Block);
				PutBytes(OutData, Data.data() + At, Size);
			}
			Align();
			return std::make_pair(Offset, static_cast<uint64_t>(Data.size()));
		};
		const auto MetaOf = [&Container](const FBytes& Data)
		{
			uint8_t Hash[20] = {};
			Container.Sha1(Data, Hash);
			std::string Meta(reinterpret_cast<const char*>(Hash), 20);
			Meta.resize(MetaSize, '\0');
			return Meta;
		};

		for (const FPackage& Package : Wanted)
		{
			for (const FChunk& Chunk : Package.Chunks)
			{
				const size_t Existing = static_cast<size_t>(std::find(Toc.Ids.begin(), Toc.Ids.end(), Chunk.Id) - Toc.Ids.begin());
				if (Existing < Toc.Ids.size())
				{
					Toc.Spans[Existing] = Append(Chunk.Data);
					Toc.Metas[Existing] = MetaOf(Chunk.Data);
					continue;
				}
				const uint8_t Type = TypeOfChunk(Chunk.Id);
				const std::string Path = Container.ContentRoot + Package.Name.substr(6) + (Type == 2 ? ".uasset" : Type == 3 ? ".ubulk" : Type == 4 ? ".uptnl" : ".m.ubulk");
				Toc.Index.Include(Path);
				Toc.Index.Files[static_cast<uint32_t>(Toc.Ids.size())] = Path.substr(Toc.Index.Mount.size());
				Toc.Ids.push_back(Chunk.Id);
				Toc.Spans.push_back(Append(Chunk.Data));
				Toc.Metas.push_back(MetaOf(Chunk.Data));
			}
			OutAdded.push_back(Package.Name);
		}
		FBytes NewHeader;
		Header.Write(NewHeader);
		Toc.Spans[HeaderIndex] = Append(NewHeader);
		Toc.Metas[HeaderIndex] = MetaOf(NewHeader);
		Toc.Write(OutToc);
		std::sort(OutAdded.begin(), OutAdded.end());
		return true;
	}
}
