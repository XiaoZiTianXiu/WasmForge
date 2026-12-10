// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Math/Color.h"
#include "Misc/Guid.h"
#include "DoodleEditorColor.generated.h"

namespace UE::Doodle
{

USTRUCT()
struct FDoodleEditorColor
{
	GENERATED_BODY()

	static FDoodleEditorColor CreateColor(FLinearColor InColor);

	FDoodleEditorColor();

	FGuid GetId() const
	{
		return Id;
	}

	FLinearColor GetColor() const
	{
		return Color;
	}

private:
	/** Transient identifier for a specific color */
	FGuid Id;

	UPROPERTY(EditAnywhere, Category="Doodle")
	FLinearColor Color = FLinearColor::White;
};

} // UE::Doodle
