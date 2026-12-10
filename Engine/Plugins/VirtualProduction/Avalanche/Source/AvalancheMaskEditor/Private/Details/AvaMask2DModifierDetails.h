// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IDetailCustomization.h"
#include "Mask2D/AvaMask2DBaseModifier.h"

class FAvaMask2DModifierDetails
	: public IDetailCustomization
{
public:
	static TSharedRef<IDetailCustomization> MakeInstance()
	{
		return MakeShared<FAvaMask2DModifierDetails>();
	}

	virtual void CustomizeDetails(IDetailLayoutBuilder& InDetailBuilder) override;
};
