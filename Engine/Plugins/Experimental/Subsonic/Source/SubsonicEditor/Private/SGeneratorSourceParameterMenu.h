// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Map.h"
#include "Containers/Array.h"
#include "Delegates/Delegate.h"
#include "SubsonicGeneratorSourceParameterStore.h"
#include "Templates/SharedPointer.h"
#include "UObject/NameTypes.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SCompoundWidget.h"

class SGraphActionMenu;
struct FCreateWidgetForActionData;
struct FEdGraphSchemaAction;
struct FGraphActionListBuilderBase;

// Subsonic-private wrapper around SGraphActionMenu that hosts the "Add Parameter" popup
// for FGeneratorSourceContext. Lays out a search box + tree like SMetasoundActionMenu:
// "Default" and "Graph Inputs" entries appear flat at the top level; interface entries
// nest under one collapsible row per interface name. Each row carries a DataType-colored
// icon matching the MetaSound asset editor's Members panel.
class SGeneratorSourceParameterMenu : public SCompoundWidget
{
public:
	using FAvailableSourceParameter = UE::Subsonic::FAvailableSourceParameter;
	using FGroupedCandidates = TMap<FName, TArray<FAvailableSourceParameter>>;

	DECLARE_DELEGATE_OneParam(FOnParameterSelected, FName /*ParamName*/);

	SLATE_BEGIN_ARGS(SGeneratorSourceParameterMenu)
		: _PopupWidth(300.0f)
		, _PopupHeight(400.0f)
	{ }
		// Available parameters grouped by InterfaceName, in the same shape that
		// FGeneratorSourceContext::GetAvailableParameters returns.
		SLATE_ARGUMENT(FGroupedCandidates, GroupedCandidates)

		// Fired with the selected parameter's unsanitized name. The widget dismisses
		// the surrounding menu via FSlateApplication after firing.
		SLATE_EVENT(FOnParameterSelected, OnParameterSelected)

		// Tunable popup dimensions (defaults match SMetasoundActionMenu's layout).
		SLATE_ARGUMENT(float, PopupWidth)
		SLATE_ARGUMENT(float, PopupHeight)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

private:
	void OnCollectAllActions(FGraphActionListBuilderBase& OutAllActions);
	TSharedRef<SWidget> OnCreateWidgetForAction(FCreateWidgetForActionData* InCreateData);
	void OnActionSelected(const TArray<TSharedPtr<FEdGraphSchemaAction>>& SelectedActions, ESelectInfo::Type SelectInfo);

	FGroupedCandidates GroupedCandidates;
	FOnParameterSelected OnParameterSelectedDelegate;
	TSharedPtr<SGraphActionMenu> ParameterMenu;
};
