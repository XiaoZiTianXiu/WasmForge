// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Styling/SlateStyle.h"

/**
 * Slate style set for the MetaHuman Character
 */
class FMetaHumanCharacterStyle : public FSlateStyleSet
{
public:
	static const FMetaHumanCharacterStyle& Get();

	static void Register();
	static void Unregister();

private:
	FMetaHumanCharacterStyle();
};