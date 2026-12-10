// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "IDetailCustomization.h"

struct FNamingTokenFilterArgs;

/**
 * Customization for the capture manager settings.
 */
class FCaptureManagerSettingsCustomization : public IDetailCustomization
{
public:
	static TSharedRef<IDetailCustomization> MakeInstance();
	virtual void CustomizeDetails(IDetailLayoutBuilder& InDetailBuilder) override;
	
private:
	FText GetDisplayTokenText(FNamingTokenFilterArgs InArgs) const;
};