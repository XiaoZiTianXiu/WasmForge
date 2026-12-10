// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Styling/SlateStyle.h"


/** Manages the style which provides resources for data recovery tool widgets. */
class FDataRecoveryToolStyle : public FSlateStyleSet
{
public:
	static void Register();
	static void Unregister();
	static void Shutdown();

	/** @return The Slate style set for data recovery tool widgets */
	static const FDataRecoveryToolStyle& Get();

	static void ReinitializeStyle();
	void InitPadding();

private:
	FDataRecoveryToolStyle();

	static TSharedPtr<FDataRecoveryToolStyle> DataRecoveryToolStyle;
};
