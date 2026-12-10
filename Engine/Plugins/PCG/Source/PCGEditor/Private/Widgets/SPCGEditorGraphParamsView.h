// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/SharedPointer.h"

#include "Widgets/SCompoundWidget.h"

struct FPropertyAndParent;
class FPCGEditor;
class IDetailsView;
class UPCGGraph;

/** Displays a PCGGraph's User Parameters details view. */
class SPCGEditorGraphUserParametersView final : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SPCGEditorGraphUserParametersView)	{}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, const TSharedPtr<FPCGEditor>& InPCGEditor);
	void SetGraph(UPCGGraph* InGraph);
private:
	TSharedPtr<IDetailsView> DetailsView;
};