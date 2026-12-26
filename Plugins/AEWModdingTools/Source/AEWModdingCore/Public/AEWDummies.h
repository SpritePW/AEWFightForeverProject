#pragma once

#include "CoreMinimal.h"

// Empty assets at the paths of game assets this project doesn't have, so that the links of the data tables have something to point
// at. They are never packaged: in the game the same links find the game's own assets.
namespace AEWDummies
{
	// Creates the dummies the project's data tables need and puts lost links back into the tables. Asks first.
	AEWMODDINGCORE_API void FixTableLinks();

	AEWMODDINGCORE_API bool IsDummy(const FString& PackageName);

	// Adds a dummy that another tool made to the list.
	AEWMODDINGCORE_API void Register(const FString& PackageName);

	// Dummies that would be packaged with the current cook settings, because a labelled asset is in the same folder.
	AEWMODDINGCORE_API void FindCookable(TArray<FString>& Out);
}
