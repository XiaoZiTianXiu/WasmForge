// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IHasWidgetContextMenuExtensibility.h"

class FMenuBuilder;
class FWidgetBlueprintEditor;

namespace UE::MVVM
{
class FWidgetContextMenuExtension : public IWidgetContextMenuExtension
{
	//~ Begin IWidgetContextMenuExtension overrides
	virtual void ExtendContextMenu(FMenuBuilder& MenuBuilder, TSharedRef<FWidgetBlueprintEditor> BlueprintEditor, FVector2D TargetLocation) const override;
	//~ End IWidgetContextMenuExtension overrides
};
}
