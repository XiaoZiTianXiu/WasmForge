// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/Function.h"

class UWidgetTree;
class UUserWidget;
class UWidget;

namespace UE::VCamCore
{
	/** Calls the callback for each widget, including the children of UUserWidgets. */
	VCAMCORE_API void ForEachWidgetToConsiderForVCam(UUserWidget& Widget, TFunctionRef<void(UWidget*)> Callback);

#if WITH_EDITOR
	VCAMCORE_API UWidgetTree* GetWidgetTreeThroughBlueprintAsset(UUserWidget& Widget);
#endif
}