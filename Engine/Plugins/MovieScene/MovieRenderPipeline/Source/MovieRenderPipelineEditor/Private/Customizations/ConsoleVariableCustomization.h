// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Internationalization/Internationalization.h"
#include "Graph/MovieGraphPin.h"
#include "Graph/Nodes/MovieGraphSetCVarValueNode.h"
#include "Misc/DefaultValueHelper.h"
#include "MoviePipelineConsoleVariableUtils.h"
#include "MoviePipelineConsoleVariableSetting.h"
#include "PropertyCustomizationHelpers.h"
#include "Styling/AppStyle.h"
#include "Styling/CoreStyle.h"
#include "Views/Widgets/SConsoleVariablesEditorCustomConsoleInputBox.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SNumericEntryBox.h"
#include "Widgets/Layout/SWidgetSwitcher.h"

#define LOCTEXT_NAMESPACE "SMoviePipelineEditor"

/* Customizes how console variables are displayed in the details pane. */
class FConsoleVariablesDetailsCustomization : public IPropertyTypeCustomization
{
public:
	static TSharedRef<IPropertyTypeCustomization> MakeInstance()
	{
		return MakeShared<FConsoleVariablesDetailsCustomization>();
	}

protected:
	//~ Begin IPropertyTypeCustomization interface
	virtual void CustomizeHeader(TSharedRef<IPropertyHandle> InStructPropertyHandle, FDetailWidgetRow& HeaderRow, IPropertyTypeCustomizationUtils& CustomizationUtils) override
	{
		const TSharedRef<IPropertyHandle> NameProp = InStructPropertyHandle->GetChildHandle(GET_MEMBER_NAME_CHECKED(FMoviePipelineConsoleVariableEntry, Name)).ToSharedRef();
		const TSharedRef<IPropertyHandle> ValueProp = InStructPropertyHandle->GetChildHandle(GET_MEMBER_NAME_CHECKED(FMoviePipelineConsoleVariableEntry, Value)).ToSharedRef();
		const TSharedRef<IPropertyHandle> IsEnabledProp = InStructPropertyHandle->GetChildHandle(GET_MEMBER_NAME_CHECKED(FMoviePipelineConsoleVariableEntry, bIsEnabled)).ToSharedRef();
		const TSharedRef<IPropertyHandle> ValueTypeProp = InStructPropertyHandle->GetChildHandle(GET_MEMBER_NAME_CHECKED(FMoviePipelineConsoleVariableEntry, ValueType)).ToSharedRef();
		const TSharedRef<IPropertyHandle> IntValueProp = InStructPropertyHandle->GetChildHandle(GET_MEMBER_NAME_CHECKED(FMoviePipelineConsoleVariableEntry, IntValue)).ToSharedRef();
		const TSharedRef<IPropertyHandle> BoolValueProp = InStructPropertyHandle->GetChildHandle(GET_MEMBER_NAME_CHECKED(FMoviePipelineConsoleVariableEntry, bBoolValue)).ToSharedRef();
		const TSharedRef<IPropertyHandle> StringValueProp = InStructPropertyHandle->GetChildHandle(GET_MEMBER_NAME_CHECKED(FMoviePipelineConsoleVariableEntry, StringValue)).ToSharedRef();

		TArray<UObject*> OuterObjects;
		InStructPropertyHandle->GetOuterObjects(OuterObjects);
		const bool bIsMovieGraphSetCVarNode = OuterObjects.Num() == 1 && Cast<UMovieGraphSetCVarValueNode>(OuterObjects[0]) != nullptr;
		const TSharedRef<FString> LastCommittedName = MakeShared<FString>();
		NameProp->GetValue(*LastCommittedName);

		HeaderRow.OverrideResetToDefault(FResetToDefaultOverride::Hide());

		// Action for deleting a cvar from the parent array
		const FExecuteAction DeleteAction = FExecuteAction::CreateLambda([InStructPropertyHandle]
		{
			const TSharedPtr<IPropertyHandleArray> ParentPropertyHandleArray = InStructPropertyHandle->GetParentHandle()->AsArray();
			const int32 ArrayIndex = InStructPropertyHandle->IsValidHandle() ? InStructPropertyHandle->GetIndexInArray() : INDEX_NONE;
			if (ParentPropertyHandleArray.IsValid() && ArrayIndex >= 0)
			{
				ParentPropertyHandleArray->DeleteItem(ArrayIndex);
			}
		});

		TSharedRef<SWidget> ValueWidget = SNew(SSpinBox<float>)
			.IsEnabled(this, &FConsoleVariablesDetailsCustomization::IsValueEnabled, IsEnabledProp, InStructPropertyHandle)
			.MaxFractionalDigits(3)
			.Font(CustomizationUtils.GetRegularFont())
			.Value(this, &FConsoleVariablesDetailsCustomization::GetConsoleVariableValue, ValueProp)
			.OnValueChanged(this, &FConsoleVariablesDetailsCustomization::OnConsoleVariableValueChanged, ValueProp)
			.OnValueCommitted(this, &FConsoleVariablesDetailsCustomization::OnConsoleVariableValueCommitted, ValueProp)
			.ToolTipText(this, &FConsoleVariablesDetailsCustomization::GetConsoleVariableTooltip, InStructPropertyHandle);

		if (bIsMovieGraphSetCVarNode)
		{
			ValueWidget = SNew(SWidgetSwitcher)
				.WidgetIndex(this, &FConsoleVariablesDetailsCustomization::GetValueWidgetIndex, ValueTypeProp)
				.IsEnabled(this, &FConsoleVariablesDetailsCustomization::IsValueEnabled, IsEnabledProp, InStructPropertyHandle)
				+ SWidgetSwitcher::Slot()
				[
					ValueProp->CreatePropertyValueWidget(false)
				]
				+ SWidgetSwitcher::Slot()
				[
					IntValueProp->CreatePropertyValueWidget(false)
				]
				+ SWidgetSwitcher::Slot()
				[
					BoolValueProp->CreatePropertyValueWidget(false)
				]
				+ SWidgetSwitcher::Slot()
				[
					StringValueProp->CreatePropertyValueWidget(false)
				];
		}

		HeaderRow
		.WholeRowContent()
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.Padding(0.f, bIsMovieGraphSetCVarNode ? 0.f : 2.f)
			.AutoWidth()
			.HAlign(HAlign_Left)
			[
				SNew(SCheckBox)
				.IsChecked(this, &FConsoleVariablesDetailsCustomization::GetIsEnabledCheckBoxState, IsEnabledProp)
				.OnCheckStateChanged(this, &FConsoleVariablesDetailsCustomization::OnIsEnabledCheckBoxStateChanged, IsEnabledProp)
			]

			+ SHorizontalBox::Slot()
			.Padding(5.f, bIsMovieGraphSetCVarNode ? 0.f : 2.f)
			.FillWidth(0.75f)
			[
				SNew(SHorizontalBox)

				+ SHorizontalBox::Slot()
				.FillWidth(1.f)
				.VAlign(bIsMovieGraphSetCVarNode ? VAlign_Center : VAlign_Fill)
				[
					SNew(SConsoleVariablesEditorCustomConsoleInputBox)
					.IsEnabled(this, &FConsoleVariablesDetailsCustomization::IsEnabled, IsEnabledProp)
					.Font(CustomizationUtils.GetRegularFont())
					.Padding(this, &FConsoleVariablesDetailsCustomization::GetNameWidgetPadding, ValueTypeProp, bIsMovieGraphSetCVarNode)
					.Text(this, &FConsoleVariablesDetailsCustomization::GetConsoleVariableText, NameProp)
					.HideOnFocusLost(false)
					.CommitOnFocusLost(true)
					.ClearOnCommit(false)
					.HintText(LOCTEXT("ConsoleVariableInputHintText", "Enter Console Variable"))
					.OnTextChanged(this, &FConsoleVariablesDetailsCustomization::OnConsoleVariableNameTextChanged, NameProp)
					.OnTextCommitted(this, &FConsoleVariablesDetailsCustomization::OnConsoleVariableNameTextCommitted, NameProp, ValueTypeProp, bIsMovieGraphSetCVarNode, LastCommittedName)
				]

				+ SHorizontalBox::Slot()
				.Padding(4.f, 0.f, 0.f, 0.f)
				.AutoWidth()
				.VAlign(VAlign_Center)
				[
					SNew(SImage)
					.Image(FAppStyle::GetBrush("Icons.WarningWithColor"))
					.Visibility(this, &FConsoleVariablesDetailsCustomization::GetUnregisteredCVarWarningVisibility, NameProp, bIsMovieGraphSetCVarNode)
					.ToolTipText(this, &FConsoleVariablesDetailsCustomization::GetUnregisteredCVarWarningText, NameProp, ValueTypeProp)
				]
			]

			+ SHorizontalBox::Slot()
			.Padding(0.f, bIsMovieGraphSetCVarNode ? 0.f : 2.f)
			.FillWidth(0.25f)
			[
				ValueWidget
			]

			+ SHorizontalBox::Slot()
			.Padding(5.f, bIsMovieGraphSetCVarNode ? 0.f : 2.f)
			.AutoWidth()
			[
				PropertyCustomizationHelpers::MakeInsertDeleteDuplicateButton({}, DeleteAction, {})
			]
		];
	}
	
	virtual void CustomizeChildren(TSharedRef<IPropertyHandle> InStructPropertyHandle, IDetailChildrenBuilder& StructBuilder, IPropertyTypeCustomizationUtils& StructCustomizationUtils) override
	{
	}
	//~ End IPropertyTypeCustomization interface

	/* Get a CVar settings object from a property handle. Returned pointer may be invalid if the object does not exist. */
	UMoviePipelineConsoleVariableSetting* GetCVarSettingFromHandle(const TSharedPtr<IPropertyHandle>& PropertyHandle) const
	{
		if (!PropertyHandle.IsValid() || !PropertyHandle->IsValidHandle())
		{
			return nullptr;
		}
		
		TArray<UObject *> OuterObjects;
		PropertyHandle->GetOuterObjects(OuterObjects);

		if (OuterObjects.Num() != 1)
		{
			return nullptr;
		}

		// Get the outermost settings object
		return Cast<UMoviePipelineConsoleVariableSetting>(OuterObjects[0]);
	}

	/* Get a CVar entry object from a property handle. Returned pointer may be invalid if the object does not exist. */
	FMoviePipelineConsoleVariableEntry* GetEntryForHandle(const TSharedPtr<IPropertyHandle>& PropertyHandle) const
	{
		if (!PropertyHandle.IsValid() || !PropertyHandle->IsValidHandle())
		{
			return nullptr;
		}

		TArray<UObject *> OuterObjects;
		PropertyHandle->GetOuterObjects(OuterObjects);

		if (OuterObjects.Num() != 1)
		{
			return nullptr;
		}

		// Get the pointer to the ConsoleVariable struct from the first outer object
		return reinterpret_cast<FMoviePipelineConsoleVariableEntry*>(
			PropertyHandle->GetValueBaseAddress(reinterpret_cast<uint8*>(OuterObjects[0]))
		);
	}

	TWeakPtr<FConsoleVariablesEditorCommandInfo> GetCommandInfoForConsoleVariableEntry(const FMoviePipelineConsoleVariableEntry* InEntry) const
	{
		FConsoleVariablesEditorModule& ConsoleVariablesEditorModule = FConsoleVariablesEditorModule::Get();
		return ConsoleVariablesEditorModule.FindCommandInfoByName(InEntry->Name);
	}

	ECheckBoxState GetIsEnabledCheckBoxState(TSharedRef<IPropertyHandle> PropertyHandle) const
	{
		bool bValue = false;
		if (PropertyHandle->IsValidHandle() && (PropertyHandle->GetValue(bValue) != FPropertyAccess::Fail))
		{
			return bValue ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
		}

		return ECheckBoxState::Unchecked;
	}

	void OnIsEnabledCheckBoxStateChanged(ECheckBoxState NewState, TSharedRef<IPropertyHandle> PropertyHandle)
	{
		if (PropertyHandle->IsValidHandle())
		{
			const bool bValue = (NewState == ECheckBoxState::Checked) ? true : false;
			PropertyHandle->SetValue(bValue);
		}
	}

	bool IsEnabled(TSharedRef<IPropertyHandle> InIsEnabledPropertyHandle) const
	{
		bool bValue = false;
		if (InIsEnabledPropertyHandle->IsValidHandle() && (InIsEnabledPropertyHandle->GetValue(bValue) != FPropertyAccess::Fail))
		{
			return bValue;
		}

		return false;
	}

	bool IsValueEnabled(TSharedRef<IPropertyHandle> InIsEnabledPropertyHandle, TSharedRef<IPropertyHandle> InStructPropertyHandle) const
	{
		if (!IsEnabled(InIsEnabledPropertyHandle))
		{
			return false;
		}

		// Disable the Value field if the associated cvar is 1) exposed as a pin on the cvar node, and 2) connected.
		TArray<UObject*> OuterObjects;
		InStructPropertyHandle->GetOuterObjects(OuterObjects);
		if (OuterObjects.Num() == 1)
		{
			if (const UMovieGraphSetCVarValueNode* SetCVarNode = Cast<UMovieGraphSetCVarValueNode>(OuterObjects[0]))
			{
				if (const FMoviePipelineConsoleVariableEntry* Entry = GetEntryForHandle(InStructPropertyHandle))
				{
					const FName CVarName(Entry->Name.TrimStartAndEnd());
					const UMovieGraphPin* ValuePin = SetCVarNode->GetInputPin(CVarName);
					return !ValuePin || !ValuePin->IsConnected();
				}
			}
		}

		return true;
	}

	FText GetConsoleVariableText(TSharedRef<IPropertyHandle> PropertyHandle) const
	{
		FString Value;
		if (PropertyHandle->IsValidHandle() && (PropertyHandle->GetValue(Value) != FPropertyAccess::Fail))
		{
			return FText::FromString(Value);
		}

		return FText();
	}

	void OnConsoleVariableNameTextChanged(const FText& NewText, TSharedRef<IPropertyHandle> PropertyHandle)
	{
		if (PropertyHandle->IsValidHandle())
		{
			PropertyHandle->SetValue(NewText.ToString(), EPropertyValueSetFlags::InteractiveChange);
		}
	}

	void OnConsoleVariableNameTextCommitted(
		const FText& NewText,
		TSharedRef<IPropertyHandle> PropertyHandle,
		TSharedRef<IPropertyHandle> ValueTypePropertyHandle,
		const bool bInferType,
		TSharedRef<FString> LastCommittedName)
	{
		if (PropertyHandle->IsValidHandle())
		{
			PropertyHandle->SetValue(NewText.ToString());

			const FString NewName = NewText.ToString().TrimStartAndEnd();
			if (bInferType && !LastCommittedName->TrimStartAndEnd().Equals(NewName, ESearchCase::CaseSensitive))
			{
				const TOptional<EMoviePipelineConsoleVariableType> ValueType =
					UE::MovieRenderPipeline::FindConsoleVariableType(NewName);
				if (ValueType.IsSet())
				{
					ValueTypePropertyHandle->SetValue(static_cast<uint8>(ValueType.GetValue()));
				}
			}
			*LastCommittedName = NewText.ToString();
		}
	}

	int32 GetValueWidgetIndex(TSharedRef<IPropertyHandle> ValueTypePropertyHandle) const
	{
		uint8 ValueType = static_cast<uint8>(EMoviePipelineConsoleVariableType::Float);
		ValueTypePropertyHandle->GetValue(ValueType);
		return FMath::Clamp<int32>(ValueType, 0, 3);
	}

	FMargin GetNameWidgetPadding(
		TSharedRef<IPropertyHandle> ValueTypePropertyHandle,
		const bool bUseTypedValue) const
	{
		if (bUseTypedValue)
		{
			uint8 ValueType = static_cast<uint8>(EMoviePipelineConsoleVariableType::Float);
			ValueTypePropertyHandle->GetValue(ValueType);
			if (ValueType == static_cast<uint8>(EMoviePipelineConsoleVariableType::Float)
				|| ValueType == static_cast<uint8>(EMoviePipelineConsoleVariableType::Int))
			{
				return FCoreStyle::Get().GetWidgetStyle<FSpinBoxStyle>("NumericEntrySpinBox").TextPadding;
			}
		}

		return FCoreStyle::Get().GetWidgetStyle<FEditableTextBoxStyle>("NormalEditableTextBox").Padding;
	}

	EVisibility GetUnregisteredCVarWarningVisibility(
		TSharedRef<IPropertyHandle> NamePropertyHandle,
		const bool bIsMovieGraphSetCVarNode) const
	{
		if (!bIsMovieGraphSetCVarNode)
		{
			return EVisibility::Collapsed;
		}

		FString Name;
		NamePropertyHandle->GetValue(Name);
		Name.TrimStartAndEndInline();
		return !Name.IsEmpty() && !UE::MovieRenderPipeline::FindConsoleVariableType(Name).IsSet()
			? EVisibility::Visible
			: EVisibility::Collapsed;
	}

	FText GetUnregisteredCVarWarningText(
		TSharedRef<IPropertyHandle> NamePropertyHandle,
		TSharedRef<IPropertyHandle> ValueTypePropertyHandle) const
	{
		FString Name;
		NamePropertyHandle->GetValue(Name);

		uint8 ValueType = static_cast<uint8>(EMoviePipelineConsoleVariableType::Float);
		ValueTypePropertyHandle->GetValue(ValueType);
		return FText::Format(
			LOCTEXT("UnregisteredConsoleVariableWarning", "Console variable '{0}' is not registered, so its type cannot be inferred. The current type ({1}) will be used; new entries default to Float."),
			FText::FromString(Name.TrimStartAndEnd()),
			UEnum::GetDisplayValueAsText(static_cast<EMoviePipelineConsoleVariableType>(ValueType)));
	}

	float GetConsoleVariableValue(TSharedRef<IPropertyHandle> PropertyHandle) const
	{
		// Get the handle to the parent struct property
		const TSharedPtr<IPropertyHandle> ParentPropertyHandle = PropertyHandle->GetParentHandle();
		
		const FMoviePipelineConsoleVariableEntry* CVarEntry = GetEntryForHandle(ParentPropertyHandle);
		if (!CVarEntry)
		{
			return 0.f;
		}

		// If this cvar override is disabled, find what its value would be as if this override did not exist
		if (!CVarEntry->bIsEnabled)
		{
			// Get the non-override value of this cvar
			const UMoviePipelineConsoleVariableSetting* CVarSetting = GetCVarSettingFromHandle(ParentPropertyHandle);
			float CVarFloatValue = 0.f;

			// If we are in a settings object then use that to get the disabled value
			if (CVarSetting)
			{
				FDefaultValueHelper::ParseFloat(CVarSetting->ResolveDisabledValue(*CVarEntry), CVarFloatValue);
			}
			// Fall back to the startup value of the cvar if we're not in a settings object
			else
			{
				const TSharedPtr<FConsoleVariablesEditorCommandInfo> CommandInfo = GetCommandInfoForConsoleVariableEntry(CVarEntry).Pin();
				if (CommandInfo.IsValid())
				{
					FDefaultValueHelper::ParseFloat(CommandInfo->StartupValueAsString, CVarFloatValue);
				}
			}
			return CVarFloatValue;
		}
		
		float Value;
		if (PropertyHandle->IsValidHandle() && (PropertyHandle->GetValue(Value) != FPropertyAccess::Fail))
		{
			return Value;
		}

		return 0.f;
	}

	void OnConsoleVariableValueChanged(float Value, TSharedRef<IPropertyHandle> PropertyHandle)
	{
		if (PropertyHandle->IsValidHandle())
		{
			PropertyHandle->SetValue(Value);
		}
	}

	void OnConsoleVariableValueCommitted(float Value, ETextCommit::Type CommitType, TSharedRef<IPropertyHandle> PropertyHandle)
	{
		OnConsoleVariableValueChanged(Value, PropertyHandle);
	}

	FText GetConsoleVariableTooltip(TSharedRef<IPropertyHandle> StructPropertyHandle) const
	{
		static const FText ToolTipFormatText = LOCTEXT("CVarToolTipFormatText", "Custom Value: {0}\nPreset Value: {1}\nStartup Value: {2} (Set By {3})");
		static const FText NoPresetValueText = LOCTEXT("NoPresetValue", "None");
		
		const UMoviePipelineConsoleVariableSetting* Setting = GetCVarSettingFromHandle(StructPropertyHandle);
		const FMoviePipelineConsoleVariableEntry* CVarEntry = GetEntryForHandle(StructPropertyHandle);
		if (!CVarEntry)
		{
			return FText();
		}
		
		const TSharedPtr<FConsoleVariablesEditorCommandInfo> CommandInfo = GetCommandInfoForConsoleVariableEntry(CVarEntry).Pin();
		if (!CommandInfo.IsValid())
		{
			return FText();
		}
		
		const FString CustomValue = FString::SanitizeFloat(CVarEntry->Value);
		const FString PresetValue = Setting ? Setting->ResolvePresetValue(CVarEntry->Name) : FString();
		const FString StartupValue = CommandInfo->StartupValueAsString;
		
		return FText::Format(ToolTipFormatText,
			FText::FromString(CustomValue),
			PresetValue.IsEmpty() ? NoPresetValueText : FText::FromString(PresetValue),
			FText::FromString(StartupValue),
			FConsoleVariablesEditorCommandInfo::ConvertConsoleVariableSetByFlagToText(CommandInfo->StartupSource));
	}
};

#undef LOCTEXT_NAMESPACE
