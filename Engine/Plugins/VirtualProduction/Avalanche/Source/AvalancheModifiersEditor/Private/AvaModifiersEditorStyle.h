// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Delegates/IDelegateInstance.h"
#include "Styling/SlateStyle.h"

struct FActorModifierCoreMetadata;

class FAvaModifiersEditorStyle final : public FSlateStyleSet
{
public:
	static FAvaModifiersEditorStyle& Get()
	{
		static FAvaModifiersEditorStyle Instance;
		return Instance;
	}

	FAvaModifiersEditorStyle();
	virtual ~FAvaModifiersEditorStyle() override;

private:
	void OnModifierClassRegistered(const FActorModifierCoreMetadata& InMetadata);
};
