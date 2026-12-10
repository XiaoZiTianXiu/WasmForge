// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Widgets/Input/SNumericEntryBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SCompoundWidget.h"

#define LOCTEXT_NAMESPACE "VectorTextBox"

template <typename NumericType>
class SVectorTextBox;

template <typename NumericType>
struct TWidgetTypeTraits<SVectorTextBox<NumericType>>
{
	static constexpr bool SupportsInvalidation() { return true; }
};

// Class implementation to create 3 editable text boxes to represent vector/rotator graph pin
template <typename NumericType>
class SVectorTextBox : public SCompoundWidget
{
public:

	// Notification for numeric value committed
	DECLARE_DELEGATE_TwoParams(FOnNumericValueCommitted, NumericType, ETextCommit::Type);

	SLATE_BEGIN_ARGS( SVectorTextBox ) {}
		SLATE_ATTRIBUTE( FString, VisibleText_0 )
		SLATE_ATTRIBUTE( FString, VisibleText_1 )
		SLATE_ATTRIBUTE( FString, VisibleText_2 )
		SLATE_ATTRIBUTE( FText, Label_0 )
		SLATE_ATTRIBUTE( FText, Label_1 )
		SLATE_ATTRIBUTE( FText, Label_2 )
		SLATE_ATTRIBUTE( FText, ToolTip_0 )
		SLATE_ATTRIBUTE( FText, ToolTip_1 )
		SLATE_ATTRIBUTE( FText, ToolTip_2 )
		SLATE_EVENT( FOnNumericValueCommitted, OnNumericCommitted_Box_0 )
		SLATE_EVENT( FOnNumericValueCommitted, OnNumericCommitted_Box_1 )
		SLATE_EVENT( FOnNumericValueCommitted, OnNumericCommitted_Box_2 )
	SLATE_END_ARGS()

	// Construct editable text boxes with the appropriate getter & setter functions along with tool tip text
	void Construct( const FArguments& InArgs )
	{
		VisibleText_0 = InArgs._VisibleText_0;
		VisibleText_1 = InArgs._VisibleText_1;
		VisibleText_2 = InArgs._VisibleText_2;
		Label_0 = InArgs._Label_0;
		Label_1 = InArgs._Label_1;
		Label_2 = InArgs._Label_2;
		ToolTip_0 = InArgs._ToolTip_0;
		ToolTip_1 = InArgs._ToolTip_1;
		ToolTip_2 = InArgs._ToolTip_2;

		const FLinearColor LabelClr = FLinearColor( 1.f, 1.f, 1.f, 0.4f );

		this->ChildSlot
		[
			SNew(SVerticalBox)
			+SVerticalBox::Slot()
			.AutoHeight() 
			.Padding(0)
			[
				SNew(SHorizontalBox)
				+SHorizontalBox::Slot()
				.AutoWidth().Padding(2) .HAlign(HAlign_Fill)
				[
					// Create Text box 0 
					SNew( SNumericEntryBox<NumericType> )
					.LabelVAlign(VAlign_Center)
					.Label()
					[
						SNew( STextBlock )
						.Font( FAppStyle::GetFontStyle( "Graph.VectorEditableTextBox" ) )
						.Text( Label_0 )
						.ColorAndOpacity( LabelClr )
					]
					.Value( this, &SVectorTextBox::GetTypeInValue_0 )
					.OnValueCommitted( InArgs._OnNumericCommitted_Box_0 )
					.Font( FAppStyle::GetFontStyle( "Graph.VectorEditableTextBox" ) )
					.UndeterminedString( LOCTEXT("MultipleValues", "Multiple Values") )
					.ToolTipText( ToolTip_0 )
					.EditableTextBoxStyle( &FAppStyle::GetWidgetStyle<FEditableTextBoxStyle>( "Graph.VectorEditableTextBox" ))
					.BorderForegroundColor( FLinearColor::White )
					.BorderBackgroundColor( FLinearColor::White )
				]
				+SHorizontalBox::Slot()
				.AutoWidth().Padding(2) .HAlign(HAlign_Fill)
				[
					// Create Text box 1
					SNew( SNumericEntryBox<NumericType> )
					.LabelVAlign(VAlign_Center)
					.Label()
					[
						SNew( STextBlock )
						.Font( FAppStyle::GetFontStyle( "Graph.VectorEditableTextBox" ) )
						.Text( Label_1 )
						.ColorAndOpacity( LabelClr )
					]
					.Value( this, &SVectorTextBox::GetTypeInValue_1 )
					.OnValueCommitted( InArgs._OnNumericCommitted_Box_1 )
					.Font( FAppStyle::GetFontStyle( "Graph.VectorEditableTextBox" ) )
					.UndeterminedString( LOCTEXT("MultipleValues", "Multiple Values") )
					.ToolTipText( ToolTip_1 )
					.EditableTextBoxStyle( &FAppStyle::GetWidgetStyle<FEditableTextBoxStyle>( "Graph.VectorEditableTextBox" ))
					.BorderForegroundColor( FLinearColor::White )
					.BorderBackgroundColor( FLinearColor::White )
				]
				+SHorizontalBox::Slot()
				.AutoWidth().Padding(2) .HAlign(HAlign_Fill)
				[
					// Create Text box 2
					SNew( SNumericEntryBox<NumericType> )
					.LabelVAlign(VAlign_Center)
					.Label()
					[
						SNew( STextBlock )
						.Font( FAppStyle::GetFontStyle( "Graph.VectorEditableTextBox" ) )
						.Text( Label_2 )
						.ColorAndOpacity( LabelClr )
					]
					.Value( this, &SVectorTextBox::GetTypeInValue_2 )
					.OnValueCommitted( InArgs._OnNumericCommitted_Box_2 )
					.Font( FAppStyle::GetFontStyle( "Graph.VectorEditableTextBox" ) )
					.UndeterminedString( LOCTEXT("MultipleValues", "Multiple Values") )
					.ToolTipText( ToolTip_2 )
					.EditableTextBoxStyle( &FAppStyle::GetWidgetStyle<FEditableTextBoxStyle>( "Graph.VectorEditableTextBox" ))
					.BorderForegroundColor( FLinearColor::White )
					.BorderBackgroundColor( FLinearColor::White )
				]
			]
		];
	}

private:

	NumericType GetValueType(const FString& InString) const
	{
		static_assert(std::is_floating_point_v<NumericType>);

		if constexpr (std::is_same_v<float, NumericType>)
		{
			return FCString::Atof(*InString);
		}
		else if constexpr (std::is_same_v<double, NumericType>)
		{
			return FCString::Atod(*InString);
		}
		else
		{
			return NumericType{};
		}
	}

	// Get value for text box 0
	TOptional<NumericType> GetTypeInValue_0() const
	{
		return GetValueType(VisibleText_0.Get());
	}

	// Get value for text box 1
	TOptional<NumericType> GetTypeInValue_1() const
	{
		return GetValueType(VisibleText_1.Get());
	}

	// Get value for text box 2
	TOptional<NumericType> GetTypeInValue_2() const
	{
		return GetValueType(VisibleText_2.Get());
	}

	TAttribute<FString> VisibleText_0;
	TAttribute<FString> VisibleText_1;
	TAttribute<FString> VisibleText_2;

	TAttribute<FText> Label_0;
	TAttribute<FText> Label_1;
	TAttribute<FText> Label_2;

	TAttribute<FText> ToolTip_0;
	TAttribute<FText> ToolTip_1;
	TAttribute<FText> ToolTip_2;
};

#undef LOCTEXT_NAMESPACE
