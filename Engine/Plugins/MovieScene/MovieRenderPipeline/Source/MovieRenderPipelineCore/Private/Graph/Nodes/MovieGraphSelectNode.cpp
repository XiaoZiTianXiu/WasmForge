// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Graph/Nodes/MovieGraphSelectNode.h"

#include "MovieRenderPipelineCoreModule.h"
#include "Graph/MovieGraphConfig.h"
#include "Graph/MovieGraphPin.h"
#include "Graph/MovieGraphUtils.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Styling/AppStyle.h"
#include "UObject/NameTypes.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MovieGraphSelectNode)

namespace UE::MovieGraph::SelectNode
{
	static const FName SelectedOption("Selected Option");
	static const FName DefaultBranch("Default");
}

UMovieGraphSelectNode::UMovieGraphSelectNode()
{
	if (!HasAnyFlags(RF_ClassDefaultObject))
	{
		SelectOptions = CreateDefaultSubobject<UMovieGraphValueContainer>(TEXT("SelectOptions"));
		SelectOptions->SetValueContainerType(EMovieGraphContainerType::Array);
		SelectOptions->SetValueType(EMovieGraphValueType::String);
		SelectOptions->SetPropertyName(FName(TEXT("Options")));

		SelectedOption = CreateDefaultSubobject<UMovieGraphValueContainer>(TEXT("SelectedOption"));
		SelectedOption->SetValueType(EMovieGraphValueType::String);
		SelectedOption->SetPropertyName(FName(TEXT("Selection")));
	}
}

TArray<FMovieGraphPinProperties> UMovieGraphSelectNode::GetInputPinProperties() const
{
	TArray<FMovieGraphPinProperties> Properties;

	// Ensure the select options array is valid
	TValueOrError<FPropertyBagArrayRef, EPropertyBagResult> SelectOptionsArrayResult = SelectOptions->GetArrayRef();
	if (!SelectOptionsArrayResult.HasValue() || SelectOptionsArrayResult.HasError())
	{
		UE_LOGF(LogMovieRenderPipeline, Warning, "When generating pins on the Select node, found an invalid options array. Select node will not work as intended.");
		return Properties;
	}
	
	const FPropertyBagArrayRef SelectOptionsArray = SelectOptionsArrayResult.GetValue();
	
	// Generate branch pins for each option
	for (int32 Index = 0; Index < SelectOptionsArray.Num(); ++Index)
	{
		switch (const EMovieGraphValueType ValueType = SelectOptions->GetValueType())
		{
		case EMovieGraphValueType::Bool:
			{
				TValueOrError<bool, EPropertyBagResult> Result = SelectOptionsArray.GetValueBool(Index);
				if (Result.IsValid())
				{
					FMovieGraphPinProperties BranchProperties = FMovieGraphPinProperties::MakeBranchProperties(FName(LexToString(Result.GetValue())));
					BranchProperties.bIsBuiltIn = false;
					Properties.Add(MoveTemp(BranchProperties));
				}
			}
			break;

		case EMovieGraphValueType::Byte:
			{
				TValueOrError<uint8, EPropertyBagResult> Result = SelectOptionsArray.GetValueByte(Index);
				if (Result.IsValid())
				{
					FMovieGraphPinProperties BranchProperties = FMovieGraphPinProperties::MakeBranchProperties(FName(LexToString(Result.GetValue())));
					BranchProperties.bIsBuiltIn = false;
					Properties.Add(MoveTemp(BranchProperties));
				}
			}
			break;
			
		case EMovieGraphValueType::String:
			{
				TValueOrError<FString, EPropertyBagResult> Result = SelectOptionsArray.GetValueString(Index);
				if (Result.IsValid())
				{
					FMovieGraphPinProperties BranchProperties = FMovieGraphPinProperties::MakeBranchProperties(FName(Result.GetValue()));
					BranchProperties.bIsBuiltIn = false;
					Properties.Add(MoveTemp(BranchProperties));
				}
			}
			break;

		case EMovieGraphValueType::Int32:
			{
				TValueOrError<int32, EPropertyBagResult> Result = SelectOptionsArray.GetValueInt32(Index);
				if (Result.IsValid())
				{
					FMovieGraphPinProperties BranchProperties = FMovieGraphPinProperties::MakeBranchProperties(FName(LexToString(Result.GetValue())));
					BranchProperties.bIsBuiltIn = false;
					Properties.Add(MoveTemp(BranchProperties));
				}
			}
			break;

		case EMovieGraphValueType::Int64:
			{
				TValueOrError<int64, EPropertyBagResult> Result = SelectOptionsArray.GetValueInt64(Index);
				if (Result.IsValid())
				{
					FMovieGraphPinProperties BranchProperties = FMovieGraphPinProperties::MakeBranchProperties(FName(LexToString(Result.GetValue())));
					BranchProperties.bIsBuiltIn = false;
					Properties.Add(MoveTemp(BranchProperties));
				}
			}
			break;

		case EMovieGraphValueType::Name:
			{
				TValueOrError<FName, EPropertyBagResult> Result = SelectOptionsArray.GetValueName(Index);
				if (Result.IsValid())
				{
					FMovieGraphPinProperties BranchProperties = FMovieGraphPinProperties::MakeBranchProperties(Result.GetValue());
					BranchProperties.bIsBuiltIn = false;
					Properties.Add(MoveTemp(BranchProperties));
				}
			}
			break;

		case EMovieGraphValueType::Text:
			{
				TValueOrError<FText, EPropertyBagResult> Result = SelectOptionsArray.GetValueText(Index);
				if (Result.IsValid())
				{
					FMovieGraphPinProperties BranchProperties = FMovieGraphPinProperties::MakeBranchProperties(FName(Result.GetValue().ToString()));
					BranchProperties.bIsBuiltIn = false;
					Properties.Add(MoveTemp(BranchProperties));
				}
			}
			break;

		case EMovieGraphValueType::Enum:
			{
				const UEnum* Enum = Cast<UEnum>(SelectOptions->GetValueTypeObject());
				TValueOrError<uint8, EPropertyBagResult> Result = SelectOptionsArray.GetValueEnum(Index, Enum);
				if (Result.IsValid())
				{
					const FText DisplayName = Enum->GetDisplayNameTextByValue(Result.GetValue());
					FMovieGraphPinProperties BranchProperties = FMovieGraphPinProperties::MakeBranchProperties(FName(DisplayName.ToString()));
					BranchProperties.bIsBuiltIn = false;
					Properties.Add(MoveTemp(BranchProperties));
				}
			}
			break;
			
		default:
			const UEnum* EnumType = StaticEnum<EMovieGraphValueType>();
			UE_LOGF(LogMovieRenderPipeline, Warning, "Encountered an unexpected type in the Select node when generating pins: %ls", *EnumType->GetNameStringByValue(static_cast<uint8>(ValueType)));
			break;
		}
	}

	Properties.Add(FMovieGraphPinProperties::MakeBranchProperties(UE::MovieGraph::SelectNode::DefaultBranch));
	Properties.Add(FMovieGraphPinProperties(UE::MovieGraph::SelectNode::SelectedOption, SelectOptions->GetValueType(), SelectOptions->GetValueTypeObject(), false));
	
	return Properties;
}

TArray<FMovieGraphPinProperties> UMovieGraphSelectNode::GetOutputPinProperties() const
{
	TArray<FMovieGraphPinProperties> Properties;
	Properties.Add(FMovieGraphPinProperties::MakeBranchProperties());
	return Properties;
}

TArray<UMovieGraphPin*> UMovieGraphSelectNode::EvaluatePinsToFollow(FMovieGraphEvaluationContext& InContext) const
{
	TArray<UMovieGraphPin*> PinsToFollow;

	// If the node is disabled, follow the pin for the first option available.
	if (IsDisabled())
	{
		if (UMovieGraphPin* GraphPin = GetFirstConnectedInputPin())
		{
			PinsToFollow.Add(GraphPin);
		}
		
		return PinsToFollow;
	}

	// The resolved value of the "Selected Option" property. May come from a connection or a value specified on the node.
	TObjectPtr<UMovieGraphValueContainer> ResolvedSelectedOption;

	// Try getting the value from a connection first
	bool bGotValueFromConnection = false;
	if (UMovieGraphPin* SelectPin = GetInputPin(UE::MovieGraph::SelectNode::SelectedOption, EMovieGraphPinQueryRequirement::BuiltIn))
	{
		constexpr bool bFollowRerouteConnections = true;
		if (UMovieGraphPin* OtherPin = SelectPin->GetFirstConnectedPin(bFollowRerouteConnections))
		{
			FString ResolvedValue;
			bGotValueFromConnection = UE::MovieGraph::ResolveConnectedPinValue(SelectPin, {OtherPin}, InContext, ResolvedValue);

			if (bGotValueFromConnection)
			{
				ResolvedSelectedOption = NewObject<UMovieGraphValueContainer>();
				ResolvedSelectedOption->SetValueType(OtherPin->Properties.Type);
				ResolvedSelectedOption->SetValueTypeObject(OtherPin->Properties.TypeObject);
				ResolvedSelectedOption->SetValueSerializedString(ResolvedValue);
			}
		}
	}

	if (!bGotValueFromConnection)
	{
		ResolvedSelectedOption = SelectedOption;
	}

	// Ensure the select options array is valid
	TValueOrError<FPropertyBagArrayRef, EPropertyBagResult> SelectOptionsArrayResult = SelectOptions->GetArrayRef();
	if (!SelectOptionsArrayResult.HasValue() || SelectOptionsArrayResult.HasError())
	{
		UE_LOGF(LogMovieRenderPipeline, Warning, "When evaluating pins on the Select node, found an invalid options array. Select node will not work as intended.");
		return PinsToFollow;
	}
	
	const FPropertyBagArrayRef SelectOptionsArray = SelectOptionsArrayResult.GetValue();

	// Iterate over all select options, and follow the pin that matches the selected option
	for (int32 Index = 0; Index < SelectOptionsArray.Num(); ++Index)
	{
		if (!ensureMsgf(InputPins.IsValidIndex(Index), TEXT("Found more select options than pins on the node")))
		{
			continue;
		}
		
		const TObjectPtr<UMovieGraphPin>& InputPin = InputPins[Index];

		// If the pin isn't connected, there's no point in determining if it's a match
		if (!InputPin->IsConnected())
		{
			continue;
		}

		switch(SelectOptions->GetValueType())
		{
		case EMovieGraphValueType::Bool:
			{
				TValueOrError<bool, EPropertyBagResult> PinValue = SelectOptionsArray.GetValueBool(Index);
				bool bSelectedOption;
				if (PinValue.HasValue() && !PinValue.HasError() && ResolvedSelectedOption->GetValueBool(bSelectedOption) && (PinValue.GetValue() == bSelectedOption))
				{
					PinsToFollow.Add(InputPin);
				}
			}
			break;

		case EMovieGraphValueType::Byte:
			{
				TValueOrError<uint8, EPropertyBagResult> PinValue = SelectOptionsArray.GetValueByte(Index);
				uint8 SelectedValue;
				if (PinValue.HasValue() && !PinValue.HasError() && ResolvedSelectedOption->GetValueByte(SelectedValue) && (PinValue.GetValue() == SelectedValue))
				{
					PinsToFollow.Add(InputPin);
				}
			}
			break;

		case EMovieGraphValueType::String:
			{
				TValueOrError<FString, EPropertyBagResult> PinValue = SelectOptionsArray.GetValueString(Index);
				FString SelectedValue;
				if (PinValue.HasValue() && !PinValue.HasError() && ResolvedSelectedOption->GetValueString(SelectedValue) && (PinValue.GetValue() == SelectedValue))
				{
					PinsToFollow.Add(InputPin);
				}
			}
			break;
		
		case EMovieGraphValueType::Int32:
			{
				TValueOrError<int32, EPropertyBagResult> PinValue = SelectOptionsArray.GetValueInt32(Index);
				int32 SelectedValue;
				if (PinValue.HasValue() && !PinValue.HasError() && ResolvedSelectedOption->GetValueInt32(SelectedValue) && (PinValue.GetValue() == SelectedValue))
				{
					PinsToFollow.Add(InputPin);
				}
			}
			break;

		case EMovieGraphValueType::Int64:
			{
				TValueOrError<int64, EPropertyBagResult> PinValue = SelectOptionsArray.GetValueInt64(Index);
				int64 SelectedValue;
				if (PinValue.HasValue() && !PinValue.HasError() && ResolvedSelectedOption->GetValueInt64(SelectedValue) && (PinValue.GetValue() == SelectedValue))
				{
					PinsToFollow.Add(InputPin);
				}
			}
			break;

		case EMovieGraphValueType::Name:
			{
				TValueOrError<FName, EPropertyBagResult> PinValue = SelectOptionsArray.GetValueName(Index);
				FName SelectedValue;
				if (PinValue.HasValue() && !PinValue.HasError() && ResolvedSelectedOption->GetValueName(SelectedValue) && (PinValue.GetValue() == SelectedValue))
				{
					PinsToFollow.Add(InputPin);
				}
			}
			break;

		case EMovieGraphValueType::Text:
			{
				TValueOrError<FText, EPropertyBagResult> PinValue = SelectOptionsArray.GetValueText(Index);
				FText SelectedValue;
				if (PinValue.HasValue() && !PinValue.HasError() && ResolvedSelectedOption->GetValueText(SelectedValue) && PinValue.GetValue().EqualTo(SelectedValue))
				{
					PinsToFollow.Add(InputPin);
				}
			}
			break;
			
		case EMovieGraphValueType::Enum:
			{
				const UEnum* OptionsEnum = Cast<UEnum>(SelectOptions->GetValueTypeObject());
				const UEnum* SelectedEnum = Cast<UEnum>(ResolvedSelectedOption->GetValueTypeObject());
				
				TValueOrError<uint8, EPropertyBagResult> PinValue = SelectOptionsArray.GetValueEnum(Index, OptionsEnum);
				uint8 SelectedValue;
				
				if (OptionsEnum && SelectedEnum && PinValue.HasValue() && !PinValue.HasError() && ResolvedSelectedOption->GetValueEnum(SelectedValue, SelectedEnum) && (PinValue.GetValue() == SelectedValue))
				{
					PinsToFollow.Add(InputPin);
				}
			}
			break;

		default:
			const UEnum* EnumType = StaticEnum<EMovieGraphValueType>();
			UE_LOGF(LogMovieRenderPipeline, Warning, "Encountered an unexpected type in the Select node when following pins: %ls", *EnumType->GetNameStringByValue(static_cast<uint8>(SelectOptions->GetValueType())));
			break;
		}
	}

	// Follow the Default branch if no pins match
	if (PinsToFollow.IsEmpty())
	{
		PinsToFollow.Add(GetInputPin(UE::MovieGraph::SelectNode::DefaultBranch, EMovieGraphPinQueryRequirement::BuiltIn));
	}	

	return PinsToFollow;
}

void UMovieGraphSelectNode::SetDataType(const EMovieGraphValueType ValueType, UObject* InValueTypeObject)
{
	if (!IsDataTypeSupported(ValueType))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("%hs: The Select node does not support the %s type. Supported types are Bool, Byte, Int32, Int64, Name, String, Text, and Enum."),
			__FUNCTION__, *StaticEnum<EMovieGraphValueType>()->GetNameStringByValue(static_cast<int64>(ValueType))));
		return;
	}

	if ((ValueType == EMovieGraphValueType::Enum) && !Cast<UEnum>(InValueTypeObject))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("%hs: The Enum type requires an enum as the value type object."), __FUNCTION__));
		return;
	}

	if ((ValueType != EMovieGraphValueType::Enum) && InValueTypeObject)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("%hs: Only the Enum type uses a value type object, but '%s' was provided."), __FUNCTION__, *InValueTypeObject->GetName()));
		return;
	}

	Modify();
	SelectOptions->Modify();
	SelectedOption->Modify();

	SelectOptions->SetValueType(ValueType, InValueTypeObject);
	SelectedOption->SetValueType(ValueType, InValueTypeObject);

	UpdatePins();
}

namespace UE::MovieGraph::SelectNode::Private
{
	/**
	 * Parses a value in the string format used by SetOptions() and SetSelectedOption(). Bool, Byte, Int32, Int64, and Enum values are returned
	 * in OutIntegerValue. Name values must fit within FName's length limit. String and Text values are used as-is.
	 */
	bool ParseValue(const EMovieGraphValueType InValueType, const UEnum* InEnum, const FString& InString, int64& OutIntegerValue)
	{
		OutIntegerValue = 0;
		switch (InValueType)
		{
		case EMovieGraphValueType::Bool:
			{
				bool bValue = false;
				const bool bIsValid = UE::MovieGraph::ParseBool(InString, bValue);
				OutIntegerValue = bValue ? 1 : 0;
				return bIsValid;
			}

		case EMovieGraphValueType::Byte:
			return UE::MovieGraph::ParseInteger(InString, OutIntegerValue) && (OutIntegerValue >= MIN_uint8) && (OutIntegerValue <= MAX_uint8);

		case EMovieGraphValueType::Int32:
			return UE::MovieGraph::ParseInteger(InString, OutIntegerValue) && (OutIntegerValue >= MIN_int32) && (OutIntegerValue <= MAX_int32);

		case EMovieGraphValueType::Int64:
			return UE::MovieGraph::ParseInteger(InString, OutIntegerValue);

		case EMovieGraphValueType::Enum:
			// Pin generation and evaluation both store enum values as bytes. Options become pin labels and are returned by the getters as
			// enumerator names, so a combination of flags (which has no single name) isn't a valid option.
			return UE::MovieGraph::ParseEnum(InString, InEnum, OutIntegerValue) && InEnum->IsValidEnumValue(OutIntegerValue)
				&& (OutIntegerValue >= MIN_uint8) && (OutIntegerValue <= MAX_uint8);

		case EMovieGraphValueType::Name:
			return InString.Len() < NAME_SIZE;

		case EMovieGraphValueType::String:
		case EMovieGraphValueType::Text:
			return true;

		default:
			return false;
		}
	}

	/** Converts a Bool, Byte, Int32, Int64, or Enum value to the string format used by GetOptions() and GetSelectedOption(). */
	FString FormatIntegerValue(const EMovieGraphValueType InValueType, const UEnum* InEnum, const int64 InValue)
	{
		if (InValueType == EMovieGraphValueType::Bool)
		{
			return InValue ? TEXT("true") : TEXT("false");
		}

		if (InValueType == EMovieGraphValueType::Enum)
		{
			return InEnum ? InEnum->GetNameStringByValue(InValue) : FString();
		}

		return FString::Printf(TEXT("%lld"), InValue);
	}
}

void UMovieGraphSelectNode::SetOptions(const TArray<FString>& InOptions)
{
	using namespace UE::MovieGraph::SelectNode::Private;

	const EMovieGraphValueType ValueType = SelectOptions->GetValueType();
	const UEnum* Enum = Cast<UEnum>(SelectOptions->GetValueTypeObject());

	if (!IsDataTypeSupported(ValueType))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("%hs: The node's data type (%s) is not supported; call SetDataType() first."),
			__FUNCTION__, *UE::MovieGraph::GetValueTypeName(ValueType)));
		return;
	}

	// Parse everything up front so that nothing changes if any option is invalid
	TArray<int64> IntegerValues;
	IntegerValues.Reserve(InOptions.Num());
	TArray<FName> OptionPinNames;
	OptionPinNames.Reserve(InOptions.Num());
	for (const FString& Option : InOptions)
	{
		int64 IntegerValue = 0;
		if (!ParseValue(ValueType, Enum, Option, IntegerValue))
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("%hs: '%s' is not a valid %s option."), __FUNCTION__, *Option, *UE::MovieGraph::GetValueTypeName(ValueType)));
			return;
		}

		FString PinLabel = Option;
		switch (ValueType)
		{
		case EMovieGraphValueType::Bool:
		case EMovieGraphValueType::Byte:
		case EMovieGraphValueType::Int32:
		case EMovieGraphValueType::Int64:
			PinLabel = FormatIntegerValue(ValueType, Enum, IntegerValue);
			break;
		case EMovieGraphValueType::Enum:
			PinLabel = Enum->GetDisplayNameTextByValue(IntegerValue).ToString();
			break;
		default:
			break;
		}

		if (PinLabel.Len() >= NAME_SIZE)
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("%hs: Option pin names must be shorter than %d characters."), __FUNCTION__, NAME_SIZE));
			return;
		}

		const FName PinName(PinLabel);
		if ((PinName == UE::MovieGraph::SelectNode::DefaultBranch) || (PinName == UE::MovieGraph::SelectNode::SelectedOption))
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("%hs: Option '%s' conflicts with a built-in pin."), __FUNCTION__, *Option));
			return;
		}
		if (OptionPinNames.Contains(PinName))
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("%hs: Duplicate option pin name '%s'."), __FUNCTION__, *PinLabel));
			return;
		}

		IntegerValues.Add(IntegerValue);
		OptionPinNames.Add(PinName);
	}

	TValueOrError<FPropertyBagArrayRef, EPropertyBagResult> OptionsArrayResult = SelectOptions->GetArrayRef();
	if (!OptionsArrayResult.HasValue())
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("%hs: The node's options are not stored as an array."), __FUNCTION__));
		return;
	}

	Modify();
	SelectOptions->Modify();

	FPropertyBagArrayRef& OptionsArray = OptionsArrayResult.GetValue();
	OptionsArray.Resize(InOptions.Num());
	for (int32 Index = 0; Index < InOptions.Num(); ++Index)
	{
		switch (ValueType)
		{
		case EMovieGraphValueType::Bool:	OptionsArray.SetValueBool(Index, IntegerValues[Index] != 0); break;
		case EMovieGraphValueType::Byte:	OptionsArray.SetValueByte(Index, static_cast<uint8>(IntegerValues[Index])); break;
		case EMovieGraphValueType::Int32:	OptionsArray.SetValueInt32(Index, static_cast<int32>(IntegerValues[Index])); break;
		case EMovieGraphValueType::Int64:	OptionsArray.SetValueInt64(Index, IntegerValues[Index]); break;
		case EMovieGraphValueType::Name:	OptionsArray.SetValueName(Index, FName(InOptions[Index])); break;
		case EMovieGraphValueType::String:	OptionsArray.SetValueString(Index, InOptions[Index]); break;
		case EMovieGraphValueType::Text:	OptionsArray.SetValueText(Index, FText::FromString(InOptions[Index])); break;
		case EMovieGraphValueType::Enum:	OptionsArray.SetValueEnum(Index, IntegerValues[Index], Enum); break;
		default: break;
		}
	}

	// UpdatePins preserves existing pins by name, but evaluation pairs pins and options by index.
	// Order retained pins first so adding/removing pins leaves their connections on the correct options.
	bool bReorderedPins = false;
	int32 RetainedPinIndex = 0;
	for (const FName PinName : OptionPinNames)
	{
		if (UMovieGraphPin* ExistingPin = GetInputPin(PinName, EMovieGraphPinQueryRequirement::Dynamic))
		{
			const int32 ExistingPinIndex = InputPins.IndexOfByKey(ExistingPin);
			if (ExistingPinIndex != RetainedPinIndex)
			{
				InputPins.Swap(ExistingPinIndex, RetainedPinIndex);
				bReorderedPins = true;
			}
			++RetainedPinIndex;
		}
	}

	UpdatePins();
	if (bReorderedPins)
	{
		OnNodeChangedDelegate.Broadcast(this);
	}
}

TArray<FString> UMovieGraphSelectNode::GetOptions() const
{
	using namespace UE::MovieGraph::SelectNode::Private;

	TArray<FString> Options;

	const TValueOrError<FPropertyBagArrayRef, EPropertyBagResult> OptionsArrayResult = SelectOptions->GetArrayRef();
	if (!OptionsArrayResult.HasValue())
	{
		return Options;
	}

	const EMovieGraphValueType ValueType = SelectOptions->GetValueType();
	const UEnum* Enum = Cast<UEnum>(SelectOptions->GetValueTypeObject());
	const FPropertyBagArrayRef& OptionsArray = OptionsArrayResult.GetValue();

	// Converts an array element to a string, or to an empty string if it can't be read as the node's type
	auto IntegerToString = [ValueType, Enum](const auto& InResult)
	{
		return InResult.HasValue() ? FormatIntegerValue(ValueType, Enum, static_cast<int64>(InResult.GetValue())) : FString();
	};

	for (int32 Index = 0; Index < OptionsArray.Num(); ++Index)
	{
		switch (ValueType)
		{
		case EMovieGraphValueType::Bool:	Options.Add(IntegerToString(OptionsArray.GetValueBool(Index))); break;
		case EMovieGraphValueType::Byte:	Options.Add(IntegerToString(OptionsArray.GetValueByte(Index))); break;
		case EMovieGraphValueType::Int32:	Options.Add(IntegerToString(OptionsArray.GetValueInt32(Index))); break;
		case EMovieGraphValueType::Int64:	Options.Add(IntegerToString(OptionsArray.GetValueInt64(Index))); break;
		case EMovieGraphValueType::Enum:	Options.Add(IntegerToString(OptionsArray.GetValueEnumInt64(Index, Enum))); break;
		case EMovieGraphValueType::Name:	{ const TValueOrError<FName, EPropertyBagResult> Result = OptionsArray.GetValueName(Index); Options.Add(Result.HasValue() ? Result.GetValue().ToString() : FString()); break; }
		case EMovieGraphValueType::String:	{ const TValueOrError<FString, EPropertyBagResult> Result = OptionsArray.GetValueString(Index); Options.Add(Result.HasValue() ? Result.GetValue() : FString()); break; }
		case EMovieGraphValueType::Text:	{ const TValueOrError<FText, EPropertyBagResult> Result = OptionsArray.GetValueText(Index); Options.Add(Result.HasValue() ? Result.GetValue().ToString() : FString()); break; }
		default: break;
		}
	}

	return Options;
}

void UMovieGraphSelectNode::SetSelectedOption(const FString& InSelectedOption)
{
	using namespace UE::MovieGraph::SelectNode::Private;

	const EMovieGraphValueType ValueType = SelectedOption->GetValueType();
	const UEnum* Enum = Cast<UEnum>(SelectedOption->GetValueTypeObject());

	if (!IsDataTypeSupported(ValueType))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("%hs: The node's data type (%s) is not supported; call SetDataType() first."),
			__FUNCTION__, *UE::MovieGraph::GetValueTypeName(ValueType)));
		return;
	}

	int64 IntegerValue = 0;
	if (!ParseValue(ValueType, Enum, InSelectedOption, IntegerValue))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("%hs: '%s' is not a valid %s value."), __FUNCTION__, *InSelectedOption, *UE::MovieGraph::GetValueTypeName(ValueType)));
		return;
	}

	SelectedOption->Modify();

	switch (ValueType)
	{
	case EMovieGraphValueType::Bool:	SelectedOption->SetValueBool(IntegerValue != 0); break;
	case EMovieGraphValueType::Byte:	SelectedOption->SetValueByte(static_cast<uint8>(IntegerValue)); break;
	case EMovieGraphValueType::Int32:	SelectedOption->SetValueInt32(static_cast<int32>(IntegerValue)); break;
	case EMovieGraphValueType::Int64:	SelectedOption->SetValueInt64(IntegerValue); break;
	case EMovieGraphValueType::Name:	SelectedOption->SetValueName(FName(InSelectedOption)); break;
	case EMovieGraphValueType::String:	SelectedOption->SetValueString(InSelectedOption); break;
	case EMovieGraphValueType::Text:	SelectedOption->SetValueText(FText::FromString(InSelectedOption)); break;
	case EMovieGraphValueType::Enum:	SelectedOption->SetValueEnum(static_cast<uint8>(IntegerValue), Enum); break;
	default: break;
	}
}

FString UMovieGraphSelectNode::GetSelectedOption() const
{
	using namespace UE::MovieGraph::SelectNode::Private;

	const EMovieGraphValueType ValueType = SelectedOption->GetValueType();
	const UEnum* Enum = Cast<UEnum>(SelectedOption->GetValueTypeObject());

	switch (ValueType)
	{
	case EMovieGraphValueType::Bool:	{ bool bValue = false;	return SelectedOption->GetValueBool(bValue) ? FormatIntegerValue(ValueType, Enum, bValue) : FString(); }
	case EMovieGraphValueType::Byte:	{ uint8 Value = 0;		return SelectedOption->GetValueByte(Value) ? FormatIntegerValue(ValueType, Enum, Value) : FString(); }
	case EMovieGraphValueType::Int32:	{ int32 Value = 0;		return SelectedOption->GetValueInt32(Value) ? FormatIntegerValue(ValueType, Enum, Value) : FString(); }
	case EMovieGraphValueType::Int64:	{ int64 Value = 0;		return SelectedOption->GetValueInt64(Value) ? FormatIntegerValue(ValueType, Enum, Value) : FString(); }
	case EMovieGraphValueType::Enum:	{ uint8 Value = 0;		return SelectedOption->GetValueEnum(Value, Enum) ? FormatIntegerValue(ValueType, Enum, Value) : FString(); }
	case EMovieGraphValueType::Name:	{ FName Value;			return SelectedOption->GetValueName(Value) ? Value.ToString() : FString(); }
	case EMovieGraphValueType::String:	{ FString Value;		return SelectedOption->GetValueString(Value) ? Value : FString(); }
	case EMovieGraphValueType::Text:	{ FText Value;			return SelectedOption->GetValueText(Value) ? Value.ToString() : FString(); }
	default:							return FString();
	}
}

bool UMovieGraphSelectNode::IsDataTypeSupported(const EMovieGraphValueType InValueType)
{
	// Must match the types handled by GetInputPinProperties() and EvaluatePinsToFollow()
	switch (InValueType)
	{
	case EMovieGraphValueType::Bool:
	case EMovieGraphValueType::Byte:
	case EMovieGraphValueType::Int32:
	case EMovieGraphValueType::Int64:
	case EMovieGraphValueType::Name:
	case EMovieGraphValueType::String:
	case EMovieGraphValueType::Text:
	case EMovieGraphValueType::Enum:
		return true;

	default:
		return false;
	}
}

EMovieGraphValueType UMovieGraphSelectNode::GetValueType() const
{
	return SelectOptions->GetValueType();
}

const UObject* UMovieGraphSelectNode::GetValueTypeObject() const
{
	return SelectOptions->GetValueTypeObject();
}

#if WITH_EDITOR
FText UMovieGraphSelectNode::GetNodeTitle(const bool bGetDescriptive) const
{
	static const FText SelectNodeName = NSLOCTEXT("MovieGraphNodes", "NodeName_Select", "Select");
	static const FText SelectNodeNameDescription = NSLOCTEXT("MovieGraphNodes", "NodeDescription_Select", "Select\n{0}");

	if (bGetDescriptive)
	{
		if (const UEnum* Enum = Cast<UEnum>(SelectOptions->GetValueTypeObject()))
		{
			return FText::Format(SelectNodeNameDescription, FText::FromString(Enum->GetName()));
		}
	}

	return SelectNodeName;
}

FText UMovieGraphSelectNode::GetMenuCategory() const
{
	static const FText NodeCategory_Conditionals = NSLOCTEXT("MovieGraphNodes", "NodeCategory_Conditionals", "Conditionals");
	return NodeCategory_Conditionals;
}

FText UMovieGraphSelectNode::GetKeywords() const
{
	static const FText Keywords = NSLOCTEXT("MovieGraphNodes", "SelectNode_Keywords", "select if logic conditional");
	return Keywords;
}

FLinearColor UMovieGraphSelectNode::GetNodeTitleColor() const
{
	static const FLinearColor SelectNodeColor = FLinearColor(0.266f, 0.266f, 0.266f);
	return SelectNodeColor;
}

FSlateIcon UMovieGraphSelectNode::GetIconAndTint(FLinearColor& OutColor) const
{
	static const FSlateIcon SelectIcon = FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.Merge");

	OutColor = FLinearColor::White;
	return SelectIcon;
}

void UMovieGraphSelectNode::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);

	if (PropertyChangedEvent.GetPropertyName() == GET_MEMBER_NAME_CHECKED(UMovieGraphSelectNode, SelectOptions))
	{
		UpdatePins();
	}
}
#endif // WITH_EDITOR
