// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Styling/SlateStyle.h"

class FText3DEditorStyle : public FSlateStyleSet
{
public:
	FText3DEditorStyle();
	
	virtual ~FText3DEditorStyle() override;
	
	static FText3DEditorStyle& Get()
	{
		static FText3DEditorStyle StyleSet;
		return StyleSet;
	}
};