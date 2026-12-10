// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/WeakObjectPtrTemplates.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SCompoundWidget.h"

#define UE_API MODELINGEDITORUI_API

class SWidget;
class UDynamicMeshElementSelectionMechanic;
class UDynamicMeshElementSelectionMechanicContextObject;
class UInteractiveToolsContext;

class UE_EXPERIMENTAL(5.9, "The dynamic mesh element selection mechanic is experimental while the API is under active development.") SDynamicMeshElementSelectionOverlayWidget : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SDynamicMeshElementSelectionOverlayWidget)
		: _bPositionRelativeToBottom(false)
		, _DefaultLeftPadding(15.0f)
		, _DefaultVerticalPadding(15.0f)
	{}
	SLATE_ARGUMENT(bool, bPositionRelativeToBottom)
	SLATE_ARGUMENT(float, DefaultLeftPadding)
	SLATE_ARGUMENT(float, DefaultVerticalPadding)
	SLATE_END_ARGS()

	UE_API void Construct(const FArguments& InArgs);

	UE_API bool BindToContextObject(UInteractiveToolsContext* InToolsContext);
	UE_API void Reset();

private:
	UDynamicMeshElementSelectionMechanic* GetMechanic() const;
	EVisibility GetPanelVisibility() const;

	TSharedRef<SWidget> MakeSectionHeader(const FText& InLabel, const FText& InToolTip, bool& InOutExpanded, const TCHAR* InConfigKey);
	TSharedRef<SWidget> MakeTopologyControl();
	TSharedRef<SWidget> MakeElementControl();
	TSharedRef<SWidget> MakeDragToolControl();
	TSharedRef<SWidget> MakeOcclusionControls();
	TSharedRef<SWidget> MakeActionButtons();
	TSharedRef<SWidget> MakeDisplayControls();

	TWeakObjectPtr<UDynamicMeshElementSelectionMechanicContextObject> ContextObject;
	bool bExpanded = true;
	bool bDisplayExpanded = false;
};

#undef UE_API
