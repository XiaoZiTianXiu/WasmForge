// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MaterialEditor/MaterialNodes/SGraphNodeMaterialEvaluate.h"

#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SHyperlink.h"
#include "MaterialGraph/MaterialGraphNode.h"
#include "Materials/MaterialExpressionEvaluate.h"
#include "GraphEditorSettings.h"
#include "ScopedTransaction.h"
#include "HAL/PlatformProcess.h"

#define LOCTEXT_NAMESPACE "SGraphNodeMaterialEvaluate"

void SGraphNodeMaterialEvaluate::Construct(const FArguments& InArgs, class UMaterialGraphNode* InNode)
{
	this->GraphNode = InNode;
	this->MaterialNode = InNode;

	FHLSLSyntaxHighlighterMarshaller::FSyntaxTextStyle CodeStyle(
		FAppStyle::Get().GetWidgetStyle<FTextBlockStyle>("SyntaxHighlight.SourceCode.Normal"),
		FAppStyle::Get().GetWidgetStyle<FTextBlockStyle>("SyntaxHighlight.SourceCode.Operator"),
		FAppStyle::Get().GetWidgetStyle<FTextBlockStyle>("SyntaxHighlight.SourceCode.Keyword"),
		FAppStyle::Get().GetWidgetStyle<FTextBlockStyle>("SyntaxHighlight.SourceCode.String"),
		FAppStyle::Get().GetWidgetStyle<FTextBlockStyle>("SyntaxHighlight.SourceCode.Number"),
		FAppStyle::Get().GetWidgetStyle<FTextBlockStyle>("SyntaxHighlight.SourceCode.Comment"),
		FAppStyle::Get().GetWidgetStyle<FTextBlockStyle>("SyntaxHighlight.SourceCode.PreProcessorKeyword"),
		FAppStyle::Get().GetWidgetStyle<FTextBlockStyle>("SyntaxHighlight.SourceCode.Error"));

	SyntaxHighlighter = FHLSLSyntaxHighlighterMarshaller::Create(CodeStyle);

	this->SetCursor(EMouseCursor::CardinalCross);
	this->UpdateGraphNode();
}

void SGraphNodeMaterialEvaluate::CreateBelowPinControls(TSharedPtr<SVerticalBox> MainBox)
{
	SAssignNew(ShaderTextBox, SMultiLineEditableTextBox)
		.AutoWrapText(false)
		.Margin(FMargin(5, 5, 5, 5))
		.Text(this, &SGraphNodeMaterialEvaluate::GetCodeText)
		.Visibility(this, &SGraphNodeMaterialEvaluate::CodeVisibility)
		.OnTextCommitted(this, &SGraphNodeMaterialEvaluate::OnCodeTextCommitted)
		.Marshaller(SyntaxHighlighter);

	TSharedPtr<SVerticalBox> PreviewBox;
	SAssignNew(PreviewBox, SVerticalBox);

	SGraphNodeMaterialBase::CreateBelowPinControls(PreviewBox);

	MainBox->AddSlot()
	.Padding(Settings->GetNonPinNodeBodyPadding())
	.AutoHeight()
	[
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot()
		.FillWidth(1.0f)
		.Padding(FMargin(10.f, 5.f, 10.f, 10.f))
		[
			ShaderTextBox.ToSharedRef()
		]
		+ SHorizontalBox::Slot()
		.AutoWidth()
		[
			PreviewBox.ToSharedRef()
		]
	];
}

FText SGraphNodeMaterialEvaluate::GetCodeText() const
{
	UMaterialExpressionEvaluate* Expression = Cast<UMaterialExpressionEvaluate>(MaterialNode->MaterialExpression.Get());
	if (Expression)
	{
		return FText::FromString(Expression->Code);
	}
	return FText::GetEmpty();
}

void SGraphNodeMaterialEvaluate::OnCodeTextCommitted(const FText& InText, ETextCommit::Type InType)
{
	UMaterialExpressionEvaluate* Expression = Cast<UMaterialExpressionEvaluate>(MaterialNode->MaterialExpression.Get());
	if (!Expression)
	{
		return;
	}

	FString NewValue = InText.ToString();
	if (!NewValue.Equals(Expression->Code, ESearchCase::CaseSensitive))
	{
		const FScopedTransaction Transaction(LOCTEXT("EditCode_Transaction", "Edit Evaluate Code"));
		Expression->Modify();

		Expression->Code = NewValue;
		ChangeProperty(TEXT("Code"));
	}
}

EVisibility SGraphNodeMaterialEvaluate::CodeVisibility() const
{
	UMaterialExpressionEvaluate* Expression = Cast<UMaterialExpressionEvaluate>(MaterialNode->MaterialExpression.Get());
	if (!Expression)
	{
		return EVisibility::Collapsed;
	}

	return Expression->ShowCode ? EVisibility::Visible : EVisibility::Collapsed;
}

void SGraphNodeMaterialEvaluate::ChangeProperty(const TCHAR* PropertyName, bool bUpdatePreview)
{
	UMaterialExpressionEvaluate* Expression = Cast<UMaterialExpressionEvaluate>(MaterialNode->MaterialExpression.Get());
	if (!Expression)
	{
		return;
	}

	for (TFieldIterator<FProperty> It(Expression->GetClass(), EFieldIteratorFlags::IncludeSuper, EFieldIteratorFlags::ExcludeDeprecated); It; ++It)
	{
		if (It->GetName() == PropertyName)
		{
			Expression->ForcePropertyValueChanged(*It, bUpdatePreview);
			break;
		}
	}
}

void SGraphNodeMaterialEvaluate::CreateAdvancedViewArrow(TSharedPtr<SVerticalBox> MainBox)
{
	if (!MaterialNode)
	{
		return;
	}

	MainBox->AddSlot()
	.AutoHeight()
	.HAlign(HAlign_Fill)
	.VAlign(VAlign_Top)
	.Padding(3, 0, 3, 3)
	[
		SNew(SCheckBox)
		.Visibility(this, &SGraphNodeMaterialEvaluate::AdvancedViewArrowVisibility)
		.OnCheckStateChanged(this, &SGraphNodeMaterialEvaluate::OnAdvancedViewChanged)
		.IsChecked(this, &SGraphNodeMaterialEvaluate::IsAdvancedViewChecked)
		.Cursor(EMouseCursor::Default)
		.Style(FAppStyle::Get(), "Graph.Node.AdvancedView")
		[
			SNew(SHorizontalBox)
			+SHorizontalBox::Slot()
			.VAlign(VAlign_Center)
			.HAlign(HAlign_Center)
			[
				SNew(SImage)
				.Image(this, &SGraphNodeMaterialEvaluate::GetAdvancedViewArrow)
			]
		]
	];
}

EVisibility SGraphNodeMaterialEvaluate::AdvancedViewArrowVisibility() const
{
	return GraphNode ? EVisibility::Visible : EVisibility::Collapsed;
}

void SGraphNodeMaterialEvaluate::OnAdvancedViewChanged(const ECheckBoxState NewCheckedState)
{
	UMaterialExpressionEvaluate* Expression = Cast<UMaterialExpressionEvaluate>(MaterialNode->MaterialExpression.Get());
	if (!Expression)
	{
		return;
	}

	Expression->ShowCode = (NewCheckedState == ECheckBoxState::Checked);
	ChangeProperty(TEXT("ShowCode"), false);
}

ECheckBoxState SGraphNodeMaterialEvaluate::IsAdvancedViewChecked() const
{
	UMaterialExpressionEvaluate* Expression = Cast<UMaterialExpressionEvaluate>(MaterialNode->MaterialExpression.Get());
	if (!Expression)
	{
		return ECheckBoxState::Checked;
	}

	return Expression->ShowCode ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
}

const FSlateBrush* SGraphNodeMaterialEvaluate::GetAdvancedViewArrow() const
{
	UMaterialExpressionEvaluate* Expression = Cast<UMaterialExpressionEvaluate>(MaterialNode->MaterialExpression.Get());
	if (!Expression)
	{
		return FAppStyle::GetBrush(TEXT("Icons.ChevronUp"));
	}

	return FAppStyle::GetBrush(Expression->ShowCode ? TEXT("Icons.ChevronUp") : TEXT("Icons.ChevronDown"));
}

void SGraphNodeMaterialEvaluate::CreateInputSideAddButton(TSharedPtr<SVerticalBox> InputBox)
{
	TSharedRef<SButton> AddPinButton = StaticCastSharedRef<SButton>(AddPinButtonContent(
		LOCTEXT("AddInputPin", "Add Input"),
		LOCTEXT("AddInputPin_Tooltip", "Add an input to this evaluate node."),
		false /* bRightSide */
	));

	AddPinButton->SetOnClicked(FOnClicked::CreateSP(this, &SGraphNodeMaterialEvaluate::OnAddInputPinClicked));

	InputBox->AddSlot()
	.FillHeight(1.f)
	.Padding(5.f)
	.VAlign(VAlign_Bottom)
	.HAlign(HAlign_Left)
	[
		AddPinButton
	];
}

void SGraphNodeMaterialEvaluate::CreateOutputSideAddButton(TSharedPtr<SVerticalBox> OutputBox)
{
	TSharedRef<SButton> AddPinButton = StaticCastSharedRef<SButton>(AddPinButtonContent(
		LOCTEXT("AddOutputPin", "Add Output"),
		LOCTEXT("AddOutputPin_Tooltip", "Add an output to this evaluate node."),
		true /* bRightSide */
	));

	AddPinButton->SetOnClicked(FOnClicked::CreateSP(this, &SGraphNodeMaterialEvaluate::OnAddOutputPinClicked));

	OutputBox->AddSlot()
	.FillHeight(1.f)
	.Padding(5.f)
	.VAlign(VAlign_Bottom)
	.HAlign(HAlign_Right)
	[
		AddPinButton
	];
}

EVisibility SGraphNodeMaterialEvaluate::IsAddPinButtonVisible() const
{
	return EVisibility::Visible;
}

FReply SGraphNodeMaterialEvaluate::OnAddInputPinClicked()
{
	UMaterialExpressionEvaluate* Expression = Cast<UMaterialExpressionEvaluate>(MaterialNode->MaterialExpression.Get());
	if (!Expression)
	{
		return FReply::Handled();
	}

	const FScopedTransaction Transaction(LOCTEXT("AddInputPin_Transaction", "Add Input"));
	Expression->Modify();

	Expression->Inputs.Add(FMaterialExpressionEvaluateInput());

	MaterialNode->ReconstructNode();
	return FReply::Handled();
}

FReply SGraphNodeMaterialEvaluate::OnAddOutputPinClicked()
{
	UMaterialExpressionEvaluate* Expression = Cast<UMaterialExpressionEvaluate>(MaterialNode->MaterialExpression.Get());
	if (!Expression)
	{
		return FReply::Handled();
	}

	const FScopedTransaction Transaction(LOCTEXT("AddOutputPin_Transaction", "Add Output"));
	Expression->Modify();

	++Expression->NumOutputs;

	MaterialNode->ReconstructNode();
	return FReply::Handled();
}

#undef LOCTEXT_NAMESPACE
