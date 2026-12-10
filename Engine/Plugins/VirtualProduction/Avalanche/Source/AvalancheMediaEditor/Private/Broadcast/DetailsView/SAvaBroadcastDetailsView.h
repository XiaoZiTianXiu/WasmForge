// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/SharedPointer.h"
#include "Widgets/SCompoundWidget.h"

class FAvaBroadcastEditor;
class FAvaBroadcastOutputTileItem;
class IDetailsView;
struct EVisibility;

class SAvaBroadcastDetailsView : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SAvaBroadcastDetailsView) {}
	SLATE_END_ARGS()
	
	void Construct(const FArguments& InArgs, const TSharedPtr<FAvaBroadcastEditor>& InBroadcastEditor);
	virtual ~SAvaBroadcastDetailsView() override;

	bool IsMediaOutputEditingEnabled() const;
	void OnMediaOutputSelectionChanged(const TSharedPtr<FAvaBroadcastOutputTileItem>& InSelectedItem);

	EVisibility GetEmptySelectionTextVisibility() const;
	
protected:
	TWeakPtr<FAvaBroadcastEditor> BroadcastEditorWeak;
	
	TSharedPtr<IDetailsView> DetailsView;
};
