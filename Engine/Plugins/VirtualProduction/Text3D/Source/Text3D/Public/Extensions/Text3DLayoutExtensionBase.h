// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Text3DExtensionBase.h"
#include "Text3DTypes.h"
#include "Text3DLayoutExtensionBase.generated.h"

struct FText3DShapedGlyphText;

/** Extension that handles layout data for Text3D */
UCLASS(MinimalAPI, Abstract)
class UText3DLayoutExtensionBase : public UText3DExtensionBase
{
	GENERATED_BODY()

public:
	UText3DLayoutExtensionBase()
		: UText3DExtensionBase(UE::Text3D::Priority::Layout)
	{}

	virtual float GetTextHeight() const
	{
		return 0.f;
	}

	virtual FVector GetTextScale() const
	{
		return FVector::OneVector;
	}

	virtual FVector GetLineLocation(int32 LineIndex) const
	{
		return FVector::ZeroVector;
	}
};
