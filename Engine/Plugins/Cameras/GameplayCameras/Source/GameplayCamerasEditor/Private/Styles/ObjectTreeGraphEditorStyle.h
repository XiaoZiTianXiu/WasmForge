// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Styling/SlateStyle.h"

/**
 * Implements the visual style of generic object tree graph editors
 */
class FObjectTreeGraphEditorStyle final : public FSlateStyleSet
{
public:
	
	FObjectTreeGraphEditorStyle();
	virtual ~FObjectTreeGraphEditorStyle();

	static TSharedRef<FObjectTreeGraphEditorStyle> Get();

private:

	static TSharedPtr<FObjectTreeGraphEditorStyle> Singleton;
};

