// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "LayeringUncookedOnlyTypes.h"
#include "SLayerStack.h"
#include "Widgets/SCompoundWidget.h"

class UUAFLayer;
class IPropertyRowGenerator;

namespace UE::UAF::Layering
{
class SLayer : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SLayer)
		: _Layer(nullptr)
		{}
		SLATE_ARGUMENT(UUAFLayer*, Layer)
		SLATE_ARGUMENT(TWeakPtr<const SLayerStack>, WeakLayerStackWidget)
	SLATE_END_ARGS()
	
	void Construct(const FArguments& InArgs);
	virtual FReply OnMouseButtonDoubleClick(const FGeometry& InMyGeometry, const FPointerEvent& InMouseEvent) override;

private:
	const FSlateBrush* GetVisibilityBrushForLayer() const;
	const FSlateBrush* GetAdvancedSettingBrushForLayer() const;
	const FSlateBrush* GetBackgroundBrush() const;
	const FSlateBrush* GetBackgroundOverlayBrush() const;
	
	FLayerIndicatorConfig GetIndicatorConfig() const;
	void ToggleAdvancedSettingExpansion();

private:
	bool bAdvancedSettingsExpanded = false;
	TWeakObjectPtr<UUAFLayer> Layer = nullptr;
	TWeakPtr<const SLayerStack> WeakOwnerLayerStackWidget = nullptr;
	TSharedPtr<IPropertyRowGenerator> LayerRowGenerator = nullptr;
};
	
}
