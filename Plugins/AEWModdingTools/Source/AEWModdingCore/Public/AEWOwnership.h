#pragma once

#include "CoreMinimal.h"

class UDataTable;

namespace AEWOwnership
{
	enum class EHow : uint8
	{
		None,
		Set,
		Shared,
		Assets,
		Linked
	};

	struct FModInfo
	{
		FString Label;
		FString Name;
		FString Folder;
		int32 Chunk = 0;
		bool bDirectory = false;
		TArray<FString> Packages;
	};

	struct FRowOwner
	{
		FString Table;
		FString TableName;
		FName Row;
		FString Owner;
		EHow How = EHow::None;
		FString Detail;
	};

	AEWMODDINGCORE_API const FString& SharedOwner();

	AEWMODDINGCORE_API FString RegistryPath();

	AEWMODDINGCORE_API void Reload();

	AEWMODDINGCORE_API bool Save();

	AEWMODDINGCORE_API void SetOwner(const UDataTable* Table, FName Row, const FString& LabelPackage, bool bSave = true);

	AEWMODDINGCORE_API void SetOwner(const FString& TablePath, FName Row, const FString& LabelPackage, bool bSave = true);

	AEWMODDINGCORE_API void ClearOwner(const FString& TablePath, FName Row, bool bSave = true);

	AEWMODDINGCORE_API FString GetSetOwner(const FString& TablePath, FName Row);

	AEWMODDINGCORE_API FString NormalizeLabel(const FString& LabelPackage);

	AEWMODDINGCORE_API FString ModName(const FString& LabelPackage);

	AEWMODDINGCORE_API void GetMods(TArray<FModInfo>& Out);

	AEWMODDINGCORE_API void GetModTables(TArray<UDataTable*>& Out);

	AEWMODDINGCORE_API void Collect(TArray<FRowOwner>& Out, TArray<FModInfo>* OutMods = nullptr);

	AEWMODDINGCORE_API void RowsForMod(const FString& LabelPackage, bool bIncludeShared, TMap<FString, TArray<FName>>& Out);

	AEWMODDINGCORE_API int32 Prune(TArray<FString>* Log = nullptr);

	AEWMODDINGCORE_API FText HowText(EHow How);

	AEWMODDINGCORE_API void OpenPanel();
}
