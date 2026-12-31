#pragma once

#include "CoreMinimal.h"

class UMaterialInterface;

namespace AEWGameLook
{
	void Startup();

	void Shutdown();

	bool IsStandIn(const UMaterialInterface* Material);
}
