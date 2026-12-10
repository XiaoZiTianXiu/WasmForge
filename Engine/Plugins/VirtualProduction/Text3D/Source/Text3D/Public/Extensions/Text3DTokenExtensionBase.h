// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Text3DExtensionBase.h"
#include "Text3DTypes.h"
#include "Text3DTokenExtensionBase.generated.h"

/** Extension that handles text transformation */
UCLASS(MinimalAPI, Abstract)
class UText3DTokenExtensionBase : public UText3DExtensionBase
{
	GENERATED_BODY()

public:
	UText3DTokenExtensionBase()
		: UText3DExtensionBase(UE::Text3D::Priority::Token)
	{}

	/** Get the transformed text */
	virtual const FText& GetFormattedText() const
	{
		return FText::GetEmpty();
	}
};
