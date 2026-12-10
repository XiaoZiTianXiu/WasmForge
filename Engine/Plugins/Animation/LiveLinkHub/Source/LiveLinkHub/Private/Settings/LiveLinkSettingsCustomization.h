// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "IDetailCustomization.h"

/**
 * Customization for the standard Live Link settings, specifically for Live Link Hub.
 * If we ever need to customize these core settings under the LiveLink plugin, then this class
 * may need to be moved there, and either extended here or made configurable to allow certain properties hidden by LLH.
 */
class FLiveLinkSettingsCustomization final : public IDetailCustomization
{
public:
	static TSharedRef<IDetailCustomization> MakeInstance();
	virtual void CustomizeDetails(IDetailLayoutBuilder& DetailBuilder) override;
};