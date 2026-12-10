// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Math/MathFwd.h"
#include "Templates/SharedPointer.h"

class FName;
class FSlateWidgetClassData;
class FText;
class FUICommandInfo;
class SWidget;

struct AVALANCHEEDITORCORE_API FAvaEditorWidgetUtils
{
	static TArray<TSharedRef<SWidget>> GetWidgetChildrenOfClass(const TSharedPtr<SWidget>& InWidget, const FSlateWidgetClassData& InWidgetClass);

	static TSharedPtr<SWidget> FindParentWidgetWithClass(const TSharedPtr<SWidget>& InWidget, const FName& InWidgetClassName);

	static FVector2f GetWidgetScale(const SWidget* InWidget);
	static FVector2f GetWidgetScale(const TSharedRef<SWidget> InWidget);

	static FText AddKeybindToTooltip(FText InDefaultTooltip, TSharedPtr<FUICommandInfo> InCommand);
};
