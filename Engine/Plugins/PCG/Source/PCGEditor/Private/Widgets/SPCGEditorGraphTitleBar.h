// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Internationalization/Text.h"
#include "Widgets/Navigation/SBreadcrumbTrail.h"
#include "Widgets/SCompoundWidget.h"

class FPCGEditor;
class UPCGEditorGraph;

class SPCGGraphEditorTitleBar : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SPCGGraphEditorTitleBar)
		: _Graph(nullptr)
		, _Editor()
	{
	}
		SLATE_ARGUMENT(UPCGEditorGraph*, Graph)
		SLATE_ARGUMENT(TWeakPtr<FPCGEditor>, Editor)
		SLATE_ARGUMENT(TSharedPtr<SWidget>, HistoryNavigationWidget)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

protected:

	struct FBreadcrumbItem
	{
		TWeakObjectPtr<const UPCGEditorGraph> EditorGraph;
	};

	void RebuildBreadcrumbTrail();
	void OnBreadcrumbClicked(const FBreadcrumbItem& Crumb);

	static FText GetTitleForOneCrumb(TWeakObjectPtr<const UPCGEditorGraph> InWeakEditorGraph);

	/** Edited graph */
	TWeakObjectPtr<UPCGEditorGraph> EditorGraph = nullptr;

	TSharedPtr<SScrollBox> BreadcrumbTrailScrollBox;

	/** Breadcrumb trail widget */
	TSharedPtr<SBreadcrumbTrail<FBreadcrumbItem>> BreadcrumbTrail;
};
