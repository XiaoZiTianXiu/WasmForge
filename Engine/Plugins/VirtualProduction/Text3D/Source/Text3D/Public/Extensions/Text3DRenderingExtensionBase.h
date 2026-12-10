// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Text3DExtensionBase.h"
#include "Text3DTypes.h"
#include "Text3DRenderingExtensionBase.generated.h"

/** Extension that handles rendering data for Text3D */
UCLASS(MinimalAPI, Abstract)
class UText3DRenderingExtensionBase : public UText3DExtensionBase
{
	GENERATED_BODY()

public:
	UText3DRenderingExtensionBase()
		: UText3DExtensionBase(UE::Text3D::Priority::Rendering)
	{}

	virtual bool GetTextCastShadow() const
	{
		return true;
	}

	virtual bool GetTextCastHiddenShadow() const
	{
		return false;
	}

	virtual bool GetTextAffectDynamicIndirectLighting() const
	{
		return false;
	}

	virtual bool GetTextAffectIndirectLightingWhileHidden() const
	{
		return false;
	}
	
	virtual bool GetTextHoldout() const
	{
		return false;
	}
};
