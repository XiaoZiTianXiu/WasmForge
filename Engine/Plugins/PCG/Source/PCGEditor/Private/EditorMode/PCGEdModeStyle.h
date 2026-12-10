// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Styling/SlateStyle.h"

struct FSlateIcon;

/** Style details specific to the PCG Editor Mode. */
class FPCGEditorModeStyle : public FSlateStyleSet
{
public:
	static void Register();
	static void Unregister();

	static const FPCGEditorModeStyle& Get();

private:
	FPCGEditorModeStyle();
};
