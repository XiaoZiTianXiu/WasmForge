// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Styling/SlateStyle.h"

class FSmartObjectEditorStyle final : public FSlateStyleSet
{
public:
	virtual ~FSmartObjectEditorStyle();

	static FSmartObjectEditorStyle& Get();
	static void Shutdown();

	static FColor TypeColor;
private:
	FSmartObjectEditorStyle();

	static TUniquePtr<FSmartObjectEditorStyle> Instance;
};
