// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ScopedTransaction.h"
#include "Templates/UniquePtr.h"
#include "UI/Widgets/SMetaHumanCharacterEditorComboBox.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SSeparator.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/Text/STextBlock.h"

enum class ECheckBoxState : uint8;
class FNotifyHook;
class FProperty;
class FReply;
class FScopedTransaction;
class ISinglePropertyView;
class SScrollBox;
class SVerticalBox;
class UInteractiveTool;
class UInteractiveToolPropertySet;

/** View for displaying an interactive tool in the MetaHumanCharacter editor */
class SMetaHumanCharacterEditorToolView
	: public SCompoundWidget
{
	SLATE_DECLARE_WIDGET(SMetaHumanCharacterEditorToolView, SCompoundWidget)

public:
	SLATE_BEGIN_ARGS(SMetaHumanCharacterEditorToolView)
		{}

	SLATE_END_ARGS()

	/** Constructs the widget */
	void Construct(const FArguments& InArgs, UInteractiveTool* InTool);

	/** Gets the current scroll offset of the view. */
	float GetScrollOffset() const;

	/** Sets the scroll offset of the view. */
	void SetScrollOffset(float NewScrollOffset);

	/** Gets the name identifier of the view. */
	virtual const FName& GetToolViewNameID() const;

	//~ Begin SWidget interface
	virtual void OnFocusChanging(const FWeakWidgetPath& PreviousFocusPath, const FWidgetPath& NewWidgetPath, const FFocusEvent& InFocusEvent) override;
	//~ End SWidget interface

protected:
	/** Gets the Tool this view is based on. */
	virtual UInteractiveTool* GetTool() const { return Tool.Get(); }

	/** Gets the properties of the Tool this view is based on. To implement in inherited classes. */
	virtual UInteractiveToolPropertySet* GetToolProperties() const = 0;

	/** Called in the default constructor. Contains the tool view specific implementation. To implement in inherited classes. */
	virtual void MakeToolView() = 0;

	// TODO: Convert these labels to FText

	/** Creates a numeric entry widget for the given Numeric Property, if valid. */
	TSharedRef<SWidget> CreatePropertyNumericEntry(FProperty* InProperty, void* PropertyContainerPtr, const FString& InLabelOverride = TEXT(""), const int32 FractionalDigits = 2);

	/** Creates a numeric entry widget for the given Numeric Property that displays the normalized range [InMinValue, InMaxValue] */
	TSharedRef<SWidget> CreatePropertyNumericEntryNormalized(FProperty* InProperty, void* InPropertyContainerPtr, float InMinValue, float InMaxValue, const FText& InLabelOverride = FText::GetEmpty());
	
	/** Creates a spin box widget for the given Numeric Property, if valid. */
	TSharedRef<SWidget> CreatePropertySpinBoxWidget(const FText& LabelText, FProperty* Property, void* PropertyContainerPtr, const void* DefaultContainerPtr, const int32 FractionalDigits = 2);

	/** Creates a spin box widget for the given Numeric Property showing the normalized value in the UI. When the value changes the value is converted to the range [InMinValue, InMaxValue] for storage */
	TSharedRef<SWidget> CreatePropertySpinBoxWidgetNormalized(FProperty* Property, void* PropertyContainerPtr, const void* DefaultContainerPtr, float InMinValue = -1.0f, float InMaxValue = -1.0f, const FText& InLabelOverride = FText::GetEmpty());

	/** Creates a check box widget for the given Bool Property, if valid. */
	TSharedRef<SWidget> CreatePropertyCheckBoxWidget(const FText& LabelText, FProperty* Property, void* PropertyContainerPtr, const void* DefaultContainerPtr);

	/** Creates a combo box widget for the given Enum Property, if valid. */
	template<typename TEnum>
	TSharedRef<SWidget> CreatePropertyComboBoxWidget(const FText& LabelText, TEnum SelectedItem, FProperty* Property, void* PropertyContainerPtr, const void* DefaultContainerPtr)
	{
		if (!Property || !PropertyContainerPtr)
		{
			return SNullWidget::NullWidget;
		}

		return
			SNew(SVerticalBox)
			.ToolTipText(Property->GetToolTipText())

			+ SVerticalBox::Slot()
			.AutoHeight()
			[
				SNew(SHorizontalBox)

				+ SHorizontalBox::Slot()
				.HAlign(HAlign_Left)
				.VAlign(VAlign_Center)
				.MinWidth(140.f)
				.Padding(10.f, 0.f)
				.AutoWidth()
				[
					SNew(STextBlock)
					.Text(LabelText)
					.Font(FAppStyle::GetFontStyle(TEXT("PropertyWindow.NormalFont")))
					.OverflowPolicy(ETextOverflowPolicy::Ellipsis)
				]

				+ SHorizontalBox::Slot()
				.HAlign(HAlign_Left)
				.VAlign(VAlign_Center)
				.FillWidth(2.f)
				.Padding(50.f, 2.f, 4.f, 2.f)
				[
					SNew(SBox)
					.WidthOverride(120.f)
					[
						SNew(SMetaHumanCharacterEditorComboBox<TEnum>)
						.CurrentValue_Lambda([this, Property, PropertyContainerPtr]()
						{
							return GetEnumPropertyValue<TEnum>(Property, PropertyContainerPtr);
						})
						.OnSelectionChanged(this, &SMetaHumanCharacterEditorToolView::OnEnumPropertyValueChanged, Property, PropertyContainerPtr)
					]
				]

				+SHorizontalBox::Slot()
				.HAlign(HAlign_Right)
				.VAlign(VAlign_Center)
				.AutoWidth()
				[
					CreatePropertyResetButton(Property, PropertyContainerPtr, DefaultContainerPtr)
				]
			]

			+ SVerticalBox::Slot()
			.AutoHeight()
			[
				SNew(SSeparator)
				.Thickness(1.f)
			];
	}

	/** Creates a color picker widget for the given Color Property, if valid. */
	TSharedRef<SWidget> CreatePropertyColorPickerWidget(const FText& LabelText, FProperty* Property, void* PropertyContainerPtr, const void* DefaultContainerPtr);

	/** Creates a color palette picker widget for the given Color Property, if valid. */
	TSharedRef<SWidget> CreatePropertyPalettePickerWidget(FProperty* ColorProperty,
														  FProperty* ColorIndexProperty,
														  void* PropertyContainerPtr,
														  const void* DefaultContainerPtr,
														  int32 NumPaletteColumns,
														  int32 NumPaletteRows,
														  const FText& LabelText,
														  const FLinearColor& DefaultColor = FLinearColor::Transparent, 
														  UTexture2D* CustomPickerTexture = nullptr,
														  const FText& ULabelOverride = FText::GetEmpty(),
														  const FText& VLabelOverride = FText::GetEmpty());
	
	/** Creates a color picker widget using the two properties that represent the UV values to sample a texture */
	TSharedRef<SWidget> CreatePropertyUVColorPickerWidget(FProperty* PropertyU,
														  FProperty* PropertyV,
														  void* PropertyContainerPtr,
														  const void* DefaultContainerPtr,
														  const FText& ColorPickerLabel,
														  TNotNull<UTexture2D*> InColorPickerTexture,
														  const FText& ULabelOverride = FText::GetEmpty(),
														  const FText& VLabelOverride = FText::GetEmpty());

	
	/** Creates the default widget for the given Property, if valid. */
	TSharedRef<SWidget> CreatePropertyDefaultWidget(const FText& LabelText, FProperty* Property, UObject* PropertyContainerObject, FNotifyHook* NotifyHook = nullptr);

	/** Creates a reset to default button for the given Property, if valid. */
	TSharedRef<SWidget> CreatePropertyResetButton(FProperty* Property, void* PropertyContainerPtr, const void* DefaultContainerPtr);

	/** Gets the check box state according to the given Bool Property, if valid. */
	ECheckBoxState IsPropertyCheckBoxChecked(FProperty* Property, void* PropertyContainerPtr) const;

	/** Called when the check box state changes according to the given Bool Property, if valid. */
	void OnPropertyCheckStateChanged(ECheckBoxState CheckState, FProperty* Property, void* PropertyContainerPtr);

	/** Called when the mouse button is pressed on the color block of a given Color Property, if valid. */
	FReply OnColorBlockMouseButtonDown(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent, FProperty* Property, void* PropertyContainerPtr, const FString Label = TEXT(""));

	/** Gets the value of the given Numeric Property as an integer, if valid. */
	TOptional<int32> GetIntPropertyValue(FProperty* Property, void* PropertyContainerPtr) const;

	/** Gets the min value of the given Numeric Property as an integer, if valid. */
	TOptional<int32> GetIntPropertyMinValue(FProperty* Property) const;

	/** Gets the max value of the given Numeric Property as an integer, if valid. */
	TOptional<int32> GetIntPropertyMaxValue(FProperty* Property) const;

	/** Gets the value of the given Numeric Property as a float, if valid. */
	TOptional<float> GetFloatPropertyValue(FProperty* Property, void* PropertyContainerPtr) const;

	/** Gets the value of the given Numeric Property as a normalized float */
	TOptional<float> GetFloatPropertyValueNormalized(FProperty* InProperty, void* InPropertyContainerPtr, float InMinValue, float InMaxValue) const;

	/** Gets the min value of the given Numeric Property as a float, if valid. */
	TOptional<float> GetFloatPropertyMinValue(FProperty* Property) const;

	/** Gets the max value of the given Numeric Property as a float, if valid. */
	TOptional<float> GetFloatPropertyMaxValue(FProperty* Property) const;

	/** Gets the value of the given Bool Property, if valid. */
	bool GetBoolPropertyValue(FProperty* Property, void* PropertyContainerPtr) const;

	/** Gets the value of the given Enum or Byte Property, if valid. */
	template<typename TEnum>
	TEnum GetEnumPropertyValue(FProperty* Property, void* PropertyContainerPtr) const
	{
		static_assert(std::is_enum_v<TEnum>, "TEnum must be an enum type");
		using UnderT = std::underlying_type_t<TEnum>;

		uint64 PropertyValue = 0;

		if (const FEnumProperty* EnumProperty = CastField<FEnumProperty>(Property))
		{
			const FNumericProperty* UnderlyingProp = EnumProperty->GetUnderlyingProperty();
			const void* ValuePtr = EnumProperty->ContainerPtrToValuePtr<void>(PropertyContainerPtr);
			PropertyValue = UnderlyingProp->GetUnsignedIntPropertyValue(ValuePtr);
		}
		else if (const FByteProperty* ByteProperty = CastField<FByteProperty>(Property))
		{
			const void* ValuePtr = ByteProperty->ContainerPtrToValuePtr<void>(PropertyContainerPtr);
			PropertyValue = ByteProperty->GetPropertyValue(ValuePtr);
		}

		return static_cast<TEnum>(static_cast<UnderT>(PropertyValue));
	}

	/** Gets the value of the given Color Property, if valid. */
	FLinearColor GetColorPropertyValue(FProperty* Property, void* PropertyContainerPtr) const;

	/** Called before the value of a Property gets changed. */
	void OnPreEditChangeProperty(FProperty* Property, const FString Label = TEXT(""));

	/** Called after the value of a Property has been changed. */
	virtual void OnPostEditChangeProperty(FProperty* Property, bool bIsInteractive);

	/** Called when the value of a Numeric Property is changed, if valid. */
	void OnIntPropertyValueChanged(int32 Value, bool bIsInteractive, FProperty* Property, void* PropertyContainerPtr);

	/** Called when the value of a Numeric Property is changed, if valid. */
	void OnFloatPropertyValueChanged(const float Value, bool bIsInteractive, FProperty* Property, void* PropertyContainerPtr);

	/** Called when the value of the Numeric Property is committed */
	void OnIntPropertyValueCommitted(int32 Value, ETextCommit::Type Type, FProperty* Property, void* PropertyContainerPtr);

	/** called when the value of a Normalized Numeric Property is changed */
	void OnFloatPropertyNormalizedValueChanged(float Value, float InMinValue, float InMaxValue, bool bIsInteractive, FProperty* InProperty, void* InPropertyContainerPtr);

	/** Called when the value of a Numeric Property is committed, if valid. */
	void OnFloatPropertyValueCommited(const float Value, ETextCommit::Type Type, FProperty* Property, void* PropertyContainerPtr);

	/** Called when the value of a Normalized Numeric Property is committed */
	void OnFloatPropertyNormalizedValueCommited(float InValue, ETextCommit::Type InType, float InMinValue, float InMaxValue, FProperty* InProperty, void* InPropertyContainerPtr);

	/** Called when the value of a Bool Property is changed, if valid. */
	void OnBoolPropertyValueChanged(const bool Value, FProperty* Property, void* PropertyContainerPtr);

	/** Called when the value of an Enum Property is changed, if valid. */
	void OnEnumPropertyValueChanged(uint8 Value, FProperty* Property, void* PropertyContainerPtr);

	/** Called when the value of a Color Property is changed, if valid. */
	void OnColorPropertyValueChanged(FLinearColor Color, bool bIsInteractive, FProperty* Property, void* PropertyContainerPtr);

	/** Called when the reset to default button is clicked for a property. */
	FReply OnPropertyResetToDefaultClicked(FProperty* Property, void* PropertyContainerPtr, const void* DefaultContainerPtr);

	/** Gets the visibility of the reset to default button for a property. */
	EVisibility GetPropertyResetVisibility(FProperty* Property, void* PropertyContainerPtr, const void* DefaultContainerPtr) const;

	/** Returns the visibility of a property. */
	virtual EVisibility GetPropertyVisibility(FProperty* Property, void* PropertyContainerPtr) const;
	
	/** Returns whether the property is enabled. */
	virtual bool IsPropertyEnabled(FProperty* Property, void* PropertyContainerPtr) const;

	/** Cancels any outstanding property change transaction. */
	void CancelOutstandingTransaction();

	/** Unique pointer to the property change transaction. */
	TUniquePtr<FScopedTransaction> PropertyChangeTransaction;

	/** Reference to the tool view main vertical box. */
	TSharedPtr<SVerticalBox> ToolViewMainBox;

	/** Reference to the tool view scroll box. */
	TSharedPtr<SScrollBox> ToolViewScrollBox;

	/** Weak reference to the Tool this view is based on. */
	TWeakObjectPtr<UInteractiveTool> Tool;

	/** Desired Height ratio multiplier for adjusting the tool view size. */
	float ToolViewHeightRatio = 1.f;
};
