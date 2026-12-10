// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "SMassProcessorsView.h"
#include "SMassProcessor.h"

class SBox;
class SBorder;

struct FMassDebuggerProcessorData;
struct FMassDebuggerModel;

class SMassProcessorWidget : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SMassProcessorWidget) {}
	SLATE_END_ARGS()
	virtual ~SMassProcessorWidget();

	void Construct(const FArguments& InArgs, TSharedPtr<FMassDebuggerProcessorData> InDebuggerProcessorData, TSharedRef<FMassDebuggerModel> InDebuggerModel);

private:
	FReply HandleExpandTextClicked();
	FReply HandleExpandGraphClicked();
	FReply HandleSelectProcessorClicked();
	FReply HandleOpenSourceLocationClicked();
	FReply HandleShowEntitiesClicked();
	void HandleElementSelected(FName SelectedFragment);
	bool bIsExpandedText = false;
	bool bIsExpandedGraph = false;
	TSharedPtr<SBox> TextBoxContainer;
	TSharedPtr<SBox> GraphBoxContainer;
	TSharedPtr<SBorder> Border;
	TSharedPtr<FMassDebuggerProcessorData> ProcessorData;
	TSharedPtr<FMassDebuggerModel> DebuggerModel;
	const FSlateBrush* GetBorderByFragmentSelection();
	FDelegateHandle OnElementSelectionChangedHandle;
};
