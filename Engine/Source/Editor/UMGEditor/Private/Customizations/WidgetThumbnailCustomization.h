// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "IDetailCustomization.h"
#include "WidgetBlueprint.h"
#include "Input/Reply.h"

/** UI customization for WidgetBlueprint thumbnail */
class FWidgetThumbnailCustomization : public IDetailCustomization
{
public:
	static TSharedRef<IDetailCustomization> MakeInstance();
	//~ Begin IDetailCustomization Interface.
	virtual void CustomizeDetails(IDetailLayoutBuilder& DetailBuilder) override;
	//~ End IDetailCustomization Interface.

private:
	FReply LoadThumbnailFromFile();
	bool IsThumbnailAutomatic() const;
	bool IsThumbnailAutomaticAndCustom() const;

	TWeakObjectPtr<UWidgetBlueprint> WidgetBlueprint;
};
