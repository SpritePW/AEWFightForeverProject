#pragma once

#include "CoreMinimal.h"
#include "OldModImporter.h"

namespace NewModelImporter
{
	enum class EFace : uint8
	{
		None,
		GameFemale,
		GameMale,
		Own
	};

	struct FResult : OldModImporter::FResult
	{
		EFace Face = EFace::None;
		bool bWholeBody = false;
	};

	bool Import(const FString& FbxFile, FResult& Out, TArray<FString>& Log);

	void FillRequest(const FEditPartMakerTables& Tables, const FResult& Result, FPartRequest& Request, TArray<FString>& Log);
}
