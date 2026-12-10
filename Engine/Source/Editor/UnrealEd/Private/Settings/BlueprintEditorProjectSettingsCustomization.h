// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "IDetailCustomization.h"

/**
 * Implements a details customization for UBlueprintEditorProjectSettings.
 */
class FBlueprintEditorProjectSettingsCustomization : public IDetailCustomization
{
public:
	// Factory creation.
	static TSharedRef<IDetailCustomization> MakeInstance();

	// IDetailCustomization interface
	virtual void CustomizeDetails(IDetailLayoutBuilder& LayoutBuilder) override;
	// End IDetailCustomization interface
};