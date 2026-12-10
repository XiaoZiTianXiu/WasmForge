// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MaterialEditor/MaterialNodes/SGraphNodeMaterialBase.h"
#include "Text/HLSLSyntaxHighlighterMarshaller.h"
#include "Widgets/Input/SMultiLineEditableTextBox.h"

#define UE_API MATERIALEDITOR_API

template <>
struct TWidgetTypeTraits<class SGraphNodeMaterialEvaluate>
{
	static constexpr bool SupportsInvalidation() { return true; }
};

class SGraphNodeMaterialEvaluate : public SGraphNodeMaterialBase
{
public:
	SLATE_BEGIN_ARGS(SGraphNodeMaterialEvaluate){}
	SLATE_END_ARGS()

	UE_API void Construct(const FArguments& InArgs, class UMaterialGraphNode* InNode);

protected:
	// SGraphNode interface
	UE_API virtual void CreateBelowPinControls(TSharedPtr<SVerticalBox> MainBox) override;
	UE_API virtual void CreateAdvancedViewArrow(TSharedPtr<SVerticalBox> MainBox) override;
	UE_API virtual EVisibility AdvancedViewArrowVisibility() const override;
	UE_API virtual void OnAdvancedViewChanged(const ECheckBoxState NewCheckedState) override;
	UE_API virtual ECheckBoxState IsAdvancedViewChecked() const override;
	UE_API virtual const FSlateBrush* GetAdvancedViewArrow() const override;
	UE_API virtual void CreateInputSideAddButton(TSharedPtr<SVerticalBox> InputBox) override;
	UE_API virtual void CreateOutputSideAddButton(TSharedPtr<SVerticalBox> OutputBox) override;
	UE_API virtual EVisibility IsAddPinButtonVisible() const override;
	// End of SGraphNode interface

private:
	FText GetCodeText() const;
	void OnCodeTextCommitted(const FText& InText, ETextCommit::Type InType);
	EVisibility CodeVisibility() const;
	void ChangeProperty(const TCHAR* PropertyName, bool bUpdatePreview = true);
	FReply OnAddInputPinClicked();
	FReply OnAddOutputPinClicked();

protected:
	TSharedPtr<FHLSLSyntaxHighlighterMarshaller> SyntaxHighlighter;
	TSharedPtr<SMultiLineEditableTextBox> ShaderTextBox;
};

#undef UE_API
