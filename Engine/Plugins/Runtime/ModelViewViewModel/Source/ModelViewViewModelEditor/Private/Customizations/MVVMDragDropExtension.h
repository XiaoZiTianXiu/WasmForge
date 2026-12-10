// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IHasWidgetDragDropExtensibility.h"

namespace UE::MVVM
{
class FWidgetDragDropExtension : public IWidgetDragDropExtension
{
	//~ Begin IWidgetDragDropExtension overrides
	virtual bool ShouldPreventDropOnTarget(const UWidget* Target, const TSharedPtr<FDragDropOperation>& DragDropOp) const override;
	virtual FText GetDropFailureText(const UWidget* Target, const TSharedPtr<FDragDropOperation>& DragDropOp) const override;
	//~ End IWidgetDragDropExtension overrides
};
}
