// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Text3DEffectExtensionBase.h"
#include "Text3DLayoutEffectBase.generated.h"

/** Extension for layout effects on Text3D */
UCLASS(MinimalAPI, Abstract)
class UText3DLayoutEffectBase : public UText3DEffectExtensionBase
{
	GENERATED_BODY()

public:
	UText3DLayoutEffectBase()
		: UText3DEffectExtensionBase(UE::Text3D::Priority::Effect)
	{}
};
