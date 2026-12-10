// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IDetailCustomization.h"

class ALevelVariantSetsActor;
class FReply;
class IDetailLayoutBuilder;

class FLevelVariantSetsActorCustomization : public IDetailCustomization
{
public:
	FLevelVariantSetsActorCustomization();
	static TSharedRef<IDetailCustomization> MakeInstance();

	// IDetailCustomization interface
	virtual void CustomizeDetails(IDetailLayoutBuilder& DetailLayout) override;
	// End of IDetailCustomization interface

private:
	FReply OnOpenVariantManagerButtonClicked(ALevelVariantSetsActor* Actor);
	FReply OnCreateLevelVarSetsButtonClicked();
};
