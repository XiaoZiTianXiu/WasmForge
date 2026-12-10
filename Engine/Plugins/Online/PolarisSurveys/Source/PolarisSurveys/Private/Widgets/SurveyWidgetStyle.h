// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

/** Shared dark-theme colors for the survey widgets */
namespace SurveyWidgetStyle
{
	inline const FLinearColor DarkBg   (0.08f, 0.08f, 0.09f, 1.0f);
	inline const FLinearColor TextWhite(0.95f, 0.95f, 0.95f, 1.0f);
	inline const FLinearColor TextDim  (0.75f, 0.75f, 0.75f, 1.0f);
	// Soft periwinkle for the question bubble, matched to the prototype icon (sRGB ~152,184,232).
	inline const FLinearColor IconBlue (0.324f, 0.487f, 0.812f, 1.0f);
}
