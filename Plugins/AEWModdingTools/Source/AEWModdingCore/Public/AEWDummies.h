#pragma once

#include "CoreMinimal.h"

namespace AEWDummies
{
	AEWMODDINGCORE_API void FixTableLinks();

	AEWMODDINGCORE_API bool IsDummy(const FString& PackageName);

	AEWMODDINGCORE_API void Register(const FString& PackageName);

	AEWMODDINGCORE_API void FindCookable(TArray<FString>& Out);
}
