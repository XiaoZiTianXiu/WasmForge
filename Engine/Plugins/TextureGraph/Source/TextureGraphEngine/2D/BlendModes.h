// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "CoreMinimal.h"

#include "BlendModes.generated.h"

UENUM(BlueprintType)
namespace EBlendModes
{
	enum Type : int
	{
		Normal						UMETA(DisplayName = "Copy"),
		Add							UMETA(DisplayName = "Add"),
		Subtract					UMETA(DisplayName = "Subtract"),
		Multiply					UMETA(DisplayName = "Multiply"),
		Divide						UMETA(DisplayName = "Divide"),
		Difference					UMETA(DisplayName = "Difference"),
		Max 						UMETA(DisplayName = "Max"),
		Min 						UMETA(DisplayName = "Min"),
		Step						UMETA(DisplayName = "Step"),
		Overlay						UMETA(DisplayName = "Overlay"),
		// Distort						UMETA(DisplayName = "Distort")
	};
}
