// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "CoreMinimal.h"

struct FWidgetReference;

class FMenuBuilder;
class FWidgetBlueprintEditor;
class UWidgetBlueprint;

namespace UE::MVVM
{
struct FMVVMBindingEditorHelper
{
public:
	static bool CreateWidgetBindings(UWidgetBlueprint* Blueprint, TSet<FWidgetReference> Widgets, TArray<FGuid>& OutBindingIds);

};
} // namespace UE::MVVM