// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Styling/SlateStyle.h"


/**  DMX Control Console Editor Style */
class FDMXControlConsoleEditorStyle
	: public FSlateStyleSet
{
public:
	/** Constructor */
	FDMXControlConsoleEditorStyle();

	/** Desonstructor */
	virtual ~FDMXControlConsoleEditorStyle();

	/**  Returns the style instance */
	static const FDMXControlConsoleEditorStyle& Get();
};
