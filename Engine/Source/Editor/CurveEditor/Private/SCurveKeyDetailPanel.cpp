// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SCurveKeyDetailPanel.h"

#include "Containers/Array.h"
#include "CurveEditor.h"
#include "CurveEditorKeyProxy.h"
#include "Delegates/Delegate.h"
#include "DetailsViewArgs.h"
#include "IDetailTreeNode.h"
#include "IPropertyRowGenerator.h"
#include "Input/Events.h"
#include "Internationalization/Internationalization.h"
#include "Layout/Children.h"
#include "Layout/WidgetPath.h"
#include "Math/NumericLimits.h"
#include "Math/UnrealMathUtility.h"
#include "Math/Vector2D.h"
#include "Misc/AssertionMacros.h"
#include "Misc/Attribute.h"
#include "Misc/FrameNumber.h"
#include "Misc/Optional.h"
#include "Modules/ModuleManager.h"
#include "PropertyEditorModule.h"
#include "ScopedTransaction.h"
#include "SlotBase.h"
#include "Styling/AppStyle.h"
#include "Types/SlateEnums.h"
#include "UObject/Class.h"
#include "UObject/UnrealType.h"
#include "Widgets/Input/NumericTypeInterface.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SWidget.h"

class FCurveEditor;

#define LOCTEXT_NAMESPACE "SCurveEditorPanel"

void SCurveKeyDetailPanel::Construct(const FArguments& InArgs, TSharedRef<FCurveEditor> InCurveEditor)
{
	WeakCurveEditor = InCurveEditor;
	KeyDataSerialNumber = InArgs._KeyDataSerialNumber;

	FPropertyEditorModule& PropertyEditorModule = FModuleManager::LoadModuleChecked<FPropertyEditorModule>("PropertyEditor");
	FPropertyRowGeneratorArgs Args;
	Args.DefaultsOnlyVisibility = EEditDefaultsOnlyNodeVisibility::Hide;
	// Args.NotifyHook = this;

	PropertyRowGenerator = PropertyEditorModule.CreatePropertyRowGenerator(Args);
	PropertyRowGenerator->OnRowsRefreshed().AddSP(this, &SCurveKeyDetailPanel::PropertyRowsRefreshed);

	PropertyRowsRefreshed();
}

namespace UE::CurveEditor::Private
{
	/** Returns the Time value of InSelectedObject, or nullptr when the object has no Time property of type FFrameNumber. */
	static FFrameNumber* FindTimeValue(UObject* InSelectedObject, FStructProperty*& OutTimeProperty)
	{
		const FName TimePropertyName("Time");

		FStructProperty* const TimeProperty = CastField<FStructProperty>(InSelectedObject->GetClass()->FindPropertyByName(TimePropertyName));
		const bool bIsFrameNumber = TimeProperty && TimeProperty->Struct == TBaseStructure<FFrameNumber>::Get();

		OutTimeProperty = bIsFrameNumber ? TimeProperty : nullptr;

		return bIsFrameNumber ? TimeProperty->ContainerPtrToValuePtr<FFrameNumber>(InSelectedObject) : nullptr;
	}
}

/** Defines which field of a curve key an SCurveEditorMultiTypeEditingBox edits. */
enum class ECurveKeyDetailField : uint8
{
	Time,
	Value,
};

/** 
 * An editable text box that can conditionally edit times and values of keys of multiple types. 
 * Also can serve as a placeholder while properties are still being customizied, avoiding flicker.
 */
class SCurveEditorMultiTypeEditingBox : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SCurveEditorMultiTypeEditingBox)
		: _MinWidth(125.f)
		, _MaxWidth(125.f)
	{}
		SLATE_ATTRIBUTE(TOptional<float>, MinWidth)
		SLATE_ATTRIBUTE(TOptional<float>, MaxWidth)

		/** Changes whenever a curve that holds a selected key changes. */
		SLATE_ATTRIBUTE(uint32, KeyDataSerialNumber)

	SLATE_END_ARGS()

	void Construct(
		const FArguments& InArgs,
		const TArray<TWeakObjectPtr<UObject>>& InWeakSelectedObjects,
		ECurveKeyDetailField InField,
		TWeakPtr<FCurveEditor> InWeakCurveEditor)
	{
		WeakSelectedObjects = InWeakSelectedObjects;
		Field = InField;
		WeakCurveEditor = InWeakCurveEditor;
		MinWidth = InArgs._MinWidth;
		MaxWidth = InArgs._MaxWidth;
		KeyDataSerialNumber = InArgs._KeyDataSerialNumber;
		RefreshDisplayText();

		ChildSlot
		[
			SNew(SEditableTextBox)
			.Text(this, &SCurveEditorMultiTypeEditingBox::GetDisplayText)
			.OnTextChanged(this, &SCurveEditorMultiTypeEditingBox::OnTextChanged)
			.OnTextCommitted(this, &SCurveEditorMultiTypeEditingBox::OnTextCommitted)
			.SelectAllTextWhenFocused(true)
			.ClearKeyboardFocusOnCommit(false)
			.RevertTextOnEscape(true)
			.Font(FAppStyle::GetFontStyle("PropertyWindow.NormalFont"))
			.Padding(FMargin(8.0f, 4.0f, 8.0f, 4.0f))
		];
	};

	virtual FVector2D ComputeDesiredSize(float LayoutScaleMultiplier) const override
	{
		const float MinWidthVal = MinWidth.Get().Get(0.0f);
		const float MaxWidthVal = MaxWidth.Get().Get(0.0f);

		if (MinWidthVal == 0.0f && MaxWidthVal == 0.0f)
		{
			return SCompoundWidget::ComputeDesiredSize(LayoutScaleMultiplier);
		}
		else
		{
			FVector2D ChildSize = ChildSlot.GetWidget()->GetDesiredSize();

			float XVal = FMath::Max(MinWidthVal, ChildSize.X);
			if (MaxWidthVal >= MinWidthVal)
			{
				XVal = FMath::Min(MaxWidthVal, XVal);
			}

			return FVector2D(XVal, ChildSize.Y);
		}
	}

	virtual void OnFocusChanging(const FWeakWidgetPath& PreviousFocusPath, const FWidgetPath& NewWidgetPath, const FFocusEvent& InFocusEvent) override
	{
		SCompoundWidget::OnFocusChanging(PreviousFocusPath, NewWidgetPath, InFocusEvent);

		// When focus enters this box, recompute DisplayText, so the edit and the Escape revert start from the keys' current values
		const bool bIsFocusEntering = NewWidgetPath.ContainsWidget(this) && !PreviousFocusPath.ContainsWidget(this);
		if (bIsFocusEntering)
		{
			RefreshDisplayText();
			bIsTextEditedByUser = false;
		}
	}

	virtual void Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime) override
	{
		SCompoundWidget::Tick(AllottedGeometry, InCurrentTime, InDeltaTime);

		// When a curve with a selected key changed, recompute DisplayText once, so the box shows the keys' current values.
		// While the box has focus, keep DisplayText, so the recompute does not replace the text the user is typing.
		const bool bIsKeyDataChanged = KeyDataSerialNumber.Get() != DisplayedKeyDataSerialNumber;
		const bool bShouldRefresh = bIsKeyDataChanged && !HasAnyUserFocusOrFocusedDescendants();
		if (bShouldRefresh)
		{
			RefreshDisplayText();
		}
	}

private:
	/** Derives DisplayText from every selected key, and stores the KeyDataSerialNumber that DisplayText shows. */
	void RefreshDisplayText()
	{
		DisplayText = ComputeDisplayText();
		DisplayedKeyDataSerialNumber = KeyDataSerialNumber.Get();
	}

	/** Sets bIsTextEditedByUser when InNewText differs from DisplayText. */
	void OnTextChanged(const FText& InNewText)
	{
		// When the bound DisplayText is loaded, InNewText equals DisplayText, so only the user's typing sets the flag
		if (!InNewText.EqualTo(DisplayText))
		{
			bIsTextEditedByUser = true;
		}
	}

	/** Called when text was committed */
	void OnTextCommitted(const FText& InNewText, ETextCommit::Type InCommitType)
	{
		// When the user typed nothing, or pressed Escape, skip the commit, so the keys are not rewritten.
		// Typing the displayed text still commits, so rounded display values can be applied to keys that hold more precision.
		const bool bShouldCommit = bIsTextEditedByUser && InCommitType != ETextCommit::OnCleared;
		bIsTextEditedByUser = false;
		if (!bShouldCommit)
		{
			return;
		}

		const FString EnteredText = InNewText.ToString();

		const FText TransactionText = (Field == ECurveKeyDetailField::Value)
			? LOCTEXT("SetKeyValuesTransaction", "Set Key Values")
			: LOCTEXT("SetKeyTimesTransaction", "Set Key Times");
		const FScopedTransaction Transaction(TransactionText);

		for (const TWeakObjectPtr<UObject>& WeakSelectedObject : WeakSelectedObjects)
		{
			UObject* const SelectedObject = WeakSelectedObject.Get();
			if (!IsValid(SelectedObject))
			{
				continue;
			}

			if (Field == ECurveKeyDetailField::Value)
			{
				CommitValue(SelectedObject, EnteredText);
			}
			else
			{
				CommitTime(SelectedObject, EnteredText);
			}
		}

		RefreshDisplayText();
	}

	/** The interface used to display and parse key times, taken from the hosting curve editor's input (time) axis. */
	TSharedPtr<INumericTypeInterface<double>> GetTimeNumericInterface() const
	{
		const TSharedPtr<FCurveEditor> CurveEditor = WeakCurveEditor.Pin();
		return CurveEditor ? CurveEditor->GetInputAxisNumericTypeInterface() : nullptr;
	}


	/** Interpret the entered text as this key's Time and write it back in tick resolution. */
	void CommitTime(UObject* InSelectedObject, const FString& InEnteredText) const
	{
		FStructProperty* TimeProperty = nullptr;
		FFrameNumber* const TimeValuePtr = UE::CurveEditor::Private::FindTimeValue(InSelectedObject, TimeProperty);
		if (!TimeValuePtr)
		{
			return;
		}

		const TSharedPtr<INumericTypeInterface<double>> TimeNumericInterface = GetTimeNumericInterface();
		if (!TimeNumericInterface.IsValid())
		{
			return;
		}

		const TOptional<double> NewTimeInTicks = TimeNumericInterface->FromString(InEnteredText, TimeValuePtr->Value);
		if (!NewTimeInTicks.IsSet())
		{
			return;
		}

		InSelectedObject->PreEditChange(TimeProperty);
		constexpr double MinTimeInTicks = static_cast<double>(TNumericLimits<int32>::Min());
		constexpr double MaxTimeInTicks = static_cast<double>(TNumericLimits<int32>::Max());
		const double ClampedTimeInTicks = FMath::Clamp(NewTimeInTicks.GetValue(), MinTimeInTicks, MaxTimeInTicks);

		*TimeValuePtr = FFrameNumber(static_cast<int32>(FMath::RoundToInt(ClampedTimeInTicks)));
		InSelectedObject->PostEditChange();
	}

	/** Interprets the entered text as a scalar and applies it to this key's value where a value accesor is available. */
	void CommitValue(UObject* InSelectedObject, const FString& InEnteredText) const
	{
		ICurveEditorKeyProxy* const KeyProxy = Cast<ICurveEditorKeyProxy>(InSelectedObject);
		const FKeyValueScalarAccessor ValueAccessor = KeyProxy ? KeyProxy->GetKeyValueAccessor() : FKeyValueScalarAccessor();
		if (!ValueAccessor)
		{
			return;
		}

		const TOptional<double> ParsedValue = TDefaultNumericTypeInterface<double>().FromString(InEnteredText, ValueAccessor.Get());
		if (!ParsedValue.IsSet())
		{
			return;
		}

		InSelectedObject->PreEditChange(nullptr);
		ValueAccessor.Set(ParsedValue.GetValue());
		InSelectedObject->PostEditChange();
	}

	FText GetDisplayText() const
	{
		return DisplayText;
	}

	/** Derives the text of a time or value field from every selected key. "Multiple Values" when the raw key values differ, even where their display strings match. */
	FText ComputeDisplayText() const
	{
		TOptional<double> CommonValue;
		for (const TWeakObjectPtr<UObject>& WeakSelectedObject : WeakSelectedObjects)
		{
			UObject* const SelectedObject = WeakSelectedObject.Get();
			if (!IsValid(SelectedObject))
			{
				continue;
			}

			const TOptional<double> KeyValue = (Field == ECurveKeyDetailField::Value)
				? GetKeyValue(SelectedObject)
				: GetKeyTimeInTicks(SelectedObject);
			if (!KeyValue.IsSet())
			{
				continue;
			}

			if (!CommonValue.IsSet())
			{
				CommonValue = KeyValue;
			}
			else if (CommonValue.GetValue() != KeyValue.GetValue())
			{
				return LOCTEXT("MultipleValues", "Multiple Values");
			}
		}

		if (!CommonValue.IsSet())
		{
			return FText::GetEmpty();
		}

		return FText::FromString(FormatDisplayString(CommonValue.GetValue()));
	}

	/** Returns the time of InSelectedObject in ticks, or an unset value when the object has no Time property of type FFrameNumber. */
	static TOptional<double> GetKeyTimeInTicks(UObject* InSelectedObject)
	{
		FStructProperty* TimeProperty = nullptr;
		const FFrameNumber* const TimeValuePtr = UE::CurveEditor::Private::FindTimeValue(InSelectedObject, TimeProperty);

		return TimeValuePtr ? TOptional<double>(TimeValuePtr->Value) : TOptional<double>();
	}

	/** Returns the value of InSelectedObject, or an unset value when the value cannot be read as a scalar. */
	static TOptional<double> GetKeyValue(UObject* InSelectedObject)
	{
		ICurveEditorKeyProxy* const KeyProxy = Cast<ICurveEditorKeyProxy>(InSelectedObject);
		const FKeyValueScalarAccessor ValueAccessor = KeyProxy ? KeyProxy->GetKeyValueAccessor() : FKeyValueScalarAccessor();

		return ValueAccessor ? TOptional<double>(ValueAccessor.Get()) : TOptional<double>();
	}

	/** Formats InValue for this box's field. Formats a time in ticks with the curve editor's time interface, or as raw ticks when the curve editor has none. */
	FString FormatDisplayString(double InValue) const
	{
		if (Field == ECurveKeyDetailField::Value)
		{
			return TDefaultNumericTypeInterface<double>().ToString(InValue);
		}

		const TSharedPtr<INumericTypeInterface<double>> TimeNumericInterface = GetTimeNumericInterface();

		return TimeNumericInterface.IsValid()
			? TimeNumericInterface->ToString(InValue)
			: FString::FromInt(static_cast<int32>(InValue));
	}

	TAttribute< TOptional<float> > MinWidth;
	TAttribute< TOptional<float> > MaxWidth;

	TArray<TWeakObjectPtr<UObject>> WeakSelectedObjects;

	/** The curve editor for which this widget is drawn. */
	TWeakPtr<FCurveEditor> WeakCurveEditor;

	/** Defines if this is a time or a value widget */
	ECurveKeyDetailField Field = ECurveKeyDetailField::Time;

	/** Text shown in the box. Computed when the box is built, when focus enters the box, after each commit, and on the first tick after KeyDataSerialNumber changes, so an unchanged frame never walks the selected keys. */
	FText DisplayText;

	TAttribute<uint32> KeyDataSerialNumber;

	/** The KeyDataSerialNumber value that DisplayText shows. */
	uint32 DisplayedKeyDataSerialNumber = 0;

	/** True when the user changed the text since focus entered the box or since the last commit. */
	bool bIsTextEditedByUser = false;
};

void SCurveKeyDetailPanel::PropertyRowsRefreshed()
{
	TSharedPtr<SWidget> TimeWidget = nullptr;
	TSharedPtr<SWidget> ValueWidget = nullptr;
	
	const TArray<TWeakObjectPtr<UObject>>& SelectedObjects = PropertyRowGenerator->GetSelectedObjects();

	const bool bAllOfSameType = [&SelectedObjects]()
		{
			if (SelectedObjects.IsEmpty())
			{
				return true;
			}

			const UObject* const FirstSelectedObject = SelectedObjects[0].Get();
			if (!IsValid(FirstSelectedObject))
			{
				return false;
			}

			const UClass* const SelectedClass = FirstSelectedObject->GetClass();
			for (int32 ObjectIndex = 1; ObjectIndex < SelectedObjects.Num(); ObjectIndex++)
			{
				if (!SelectedObjects[ObjectIndex].IsValid() ||
					SelectedObjects[ObjectIndex]->GetClass() != SelectedClass)
				{
					return false;
				}
			}
			return true;
		}();

	// Only allow value editing when all curve keys have a scalar value accessor
	const bool bCanEditAllValues = [&SelectedObjects]()
		{
			for (const TWeakObjectPtr<UObject>& WeakSelectedObject : SelectedObjects)
			{
				UObject* const SelectedObject = WeakSelectedObject.Get();
				ICurveEditorKeyProxy* const KeyProxy = SelectedObject ? Cast<ICurveEditorKeyProxy>(SelectedObject) : nullptr;
				if (!KeyProxy || !KeyProxy->GetKeyValueAccessor())
				{
					return false;
				}
			}
			return true;
		}();

	// Only allow time editing when the curve editor provides a numeric type interface for its input (time) axis,
	// and every curve key has a Time property of type FFrameNumber.
	const bool bCanEditAllTimes = [this, &SelectedObjects]()
		{
			const TSharedPtr<FCurveEditor> CurveEditor = WeakCurveEditor.Pin();
			const bool bHasTimeNumericInterface = CurveEditor.IsValid() && CurveEditor->GetInputAxisNumericTypeInterface().IsValid();
			if (!bHasTimeNumericInterface)
			{
				return false;
			}

			for (const TWeakObjectPtr<UObject>& WeakSelectedObject : SelectedObjects)
			{
				UObject* const SelectedObject = WeakSelectedObject.Get();
				FStructProperty* TimeProperty = nullptr;
				const bool bHasFrameNumberTime = SelectedObject && UE::CurveEditor::Private::FindTimeValue(SelectedObject, TimeProperty);
				if (!bHasFrameNumberTime)
				{
					return false;
				}
			}
			return true;
		}();

	// Don't use the default properties widgets when editing more than one type.
	// The default property widget would not allow for editing these values
	if (bAllOfSameType)
	{
		for (TSharedRef<IDetailTreeNode> RootNode : PropertyRowGenerator->GetRootTreeNodes())
		{
			TArray<TSharedRef<IDetailTreeNode>> Children;
			RootNode->GetChildren(Children);

			for (TSharedRef<IDetailTreeNode> Child : Children)
			{
				TArray<TSharedRef<IDetailTreeNode>> SubChildren;
				Child->GetChildren(SubChildren);

				if (!TimeWidget.IsValid() && Child->GetNodeName() == TEXT("Time"))
				{
					FNodeWidgets NodeWidgets = Child->CreateNodeWidgets();
					TimeWidget = NodeWidgets.ValueWidget;
				}
				else if (!ValueWidget.IsValid() && Child->GetNodeName() == TEXT("Value"))
				{
					FNodeWidgets NodeWidgets = Child->CreateNodeWidgets();
					ValueWidget = NodeWidgets.ValueWidget;
				}
			}
		}

		// If either Time or Value were not found, use this ugly temporary hack until PropertyRowGenerator returns names for customized properties. This uses the first
		// two fields on the object instead of looking for "Time" and "Value". :(
		if (!TimeWidget || !ValueWidget)
		{
			TimeWidget = nullptr;
			ValueWidget = nullptr;

			for (TSharedRef<IDetailTreeNode> RootNode : PropertyRowGenerator->GetRootTreeNodes())
			{
				TArray<TSharedRef<IDetailTreeNode>> Children;
				RootNode->GetChildren(Children);

				for (TSharedRef<IDetailTreeNode> Child : Children)
				{
					if (!TimeWidget.IsValid())
					{
						FNodeWidgets NodeWidgets = Child->CreateNodeWidgets();
						TimeWidget = NodeWidgets.ValueWidget;
					}
					else if (!ValueWidget.IsValid())
					{
						FNodeWidgets NodeWidgets = Child->CreateNodeWidgets();
						ValueWidget = NodeWidgets.ValueWidget;
					}
				}
			}
		}
	}

	const bool bIsTimeWidgetFallback = !TimeWidget.IsValid();
	if (bIsTimeWidgetFallback)
	{
		TimeWidget = SNew(SCurveEditorMultiTypeEditingBox, SelectedObjects, ECurveKeyDetailField::Time, WeakCurveEditor)
			.KeyDataSerialNumber(KeyDataSerialNumber);
	}

	const bool bIsValueWidgetFallback = !ValueWidget.IsValid();
	if (bIsValueWidgetFallback)
	{
		ValueWidget = SNew(SCurveEditorMultiTypeEditingBox, SelectedObjects, ECurveKeyDetailField::Value, WeakCurveEditor)
			.KeyDataSerialNumber(KeyDataSerialNumber);
	}

	if (TimeWidget.IsValid() &&
		ValueWidget.IsValid())
	{
		// When a fallback box cannot edit every selected key, disable it, so it never takes an edit it would drop.
		// A property row widget edits its keys itself and stays enabled.
		const bool bTimeEditingBlocked = bIsTimeWidgetFallback && !bCanEditAllTimes;
		const bool bValueEditingBlocked = bIsValueWidgetFallback && !bCanEditAllValues;

		if (bTimeEditingBlocked)
		{
			TimeWidget->SetEnabled(false);
		}

		if (bValueEditingBlocked)
		{
			ValueWidget->SetEnabled(false);
		}

		FText TimeTooltip = LOCTEXT("TimeEditBoxTooltip", "The time of the selected key(s)");
		if (bTimeEditingBlocked)
		{
			TimeTooltip = bAllOfSameType
				? LOCTEXT("TimeBlocked", "The time of the selected key(s) can't be edited here.")
				: LOCTEXT("MixedKeysTimeBlocked", "The selected keys are of different types. Their times don't support multi-editing.");
		}

		FText ValueTooltip = LOCTEXT("ValueEditBoxTooltip", "The value of the selected key(s)");
		if (bValueEditingBlocked)
		{
			ValueTooltip = bAllOfSameType
				? LOCTEXT("ValueBlocked", "The value of the selected key(s) can't be edited here.")
				: LOCTEXT("MixedKeysValueBlocked", "The selected keys are of different types. Their values don't support multi-editing.");
		}

		TimeWidget->SetToolTipText(TimeTooltip);
		ValueWidget->SetToolTipText(ValueTooltip);

		ConstructChildLayout(TimeWidget.ToSharedRef(), ValueWidget.ToSharedRef());
	}
}

void SCurveKeyDetailPanel::ConstructChildLayout(
	const TSharedRef<SWidget>& TimeWidget,
	const TSharedRef<SWidget>& ValueWidget)
{
	ChildSlot
	[
		SNew(SBox)
		.VAlign(VAlign_Fill)
		.MaxDesiredWidth(FAppStyle::Get().GetFloat("CurveEditor.KeyDetailWidth"))
		[
			SNew(SHorizontalBox)

			// "Time" Edit box
			+ SHorizontalBox::Slot()
			.VAlign(VAlign_Fill)
			.Padding(4.f, 0.f, 0.f, 0.f)
			.FillWidth(0.5f)
			[
				TimeWidget
			]


			// "Value" Edit box
			+ SHorizontalBox::Slot()
			.VAlign(VAlign_Fill)
			.Padding(4.f, 0.f, 0.f, 0.f)
			.FillWidth(0.5f)
			[
				ValueWidget
			]
		]
	];
}

#undef LOCTEXT_NAMESPACE 