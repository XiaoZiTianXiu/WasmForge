// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "DetailLayoutBuilder.h"
#include "IDetailCustomization.h"
#include "IDetailPropertyRow.h"
#include "Nodes/PVTrunkTextureSetupSettings.h"

class FPVTrunkTextureSetupSettingsCustomization : public IDetailCustomization
{
public:
	static TSharedRef<IDetailCustomization> MakeInstance();

	virtual void CustomizeDetails(IDetailLayoutBuilder& DetailBuilder) override;

private:
	bool BakeTexturesButtonEnabled() const;
	FReply OnBakeTexturesClicked();

private:
	TArray<TWeakObjectPtr<UPVTrunkTextureSetupSettings>> SelectedSettings;
};
