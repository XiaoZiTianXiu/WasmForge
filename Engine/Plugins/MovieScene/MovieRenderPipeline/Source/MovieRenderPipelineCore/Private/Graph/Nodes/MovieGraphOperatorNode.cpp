// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Graph/Nodes/MovieGraphOperatorNode.h"

#include "Graph/MovieGraphConfig.h"
#include "Graph/MovieGraphPin.h"
#include "Graph/MovieGraphUtils.h"
#include "Graph/MovieGraphValueContainer.h"
#include "Internationalization/Text.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Math/UnrealMathUtility.h"
#include "MovieRenderPipelineCoreModule.h"
#include "UObject/Class.h"
#include "UObject/NameTypes.h"
#include "UObject/UObjectGlobals.h"

#if WITH_EDITOR
#include "Styling/AppStyle.h"
#endif

#include UE_INLINE_GENERATED_CPP_BY_NAME(MovieGraphOperatorNode)

#define LOCTEXT_NAMESPACE "MovieGraphNodes"

const FName UMovieGraphOperatorNode::ResultPinName("Result");

namespace UE::MovieGraph::OperatorNode::Private
{
	/** Determines if InValue is a valid value (in the format SetOperandValue() takes) for the given type. */
	bool IsValidOperandValue(const EMovieGraphValueType InValueType, const UObject* InValueTypeObject, const FString& InValue)
	{
		int64 IntegerValue = 0;
		double FloatingPointValue = 0.0;
		bool bBoolValue = false;

		switch (InValueType)
		{
		case EMovieGraphValueType::Bool:
			return UMovieGraphOperatorNode::ParseBool(InValue, bBoolValue);

		case EMovieGraphValueType::Byte:
			return UMovieGraphOperatorNode::ParseInteger(InValue, IntegerValue) && (IntegerValue >= MIN_uint8) && (IntegerValue <= MAX_uint8);

		case EMovieGraphValueType::Int32:
			return UMovieGraphOperatorNode::ParseInteger(InValue, IntegerValue) && (IntegerValue >= MIN_int32) && (IntegerValue <= MAX_int32);

		case EMovieGraphValueType::Int64:
			return UMovieGraphOperatorNode::ParseInteger(InValue, IntegerValue);

		case EMovieGraphValueType::Float:
			return UMovieGraphOperatorNode::ParseFloatingPoint(InValue, FloatingPointValue) && (FMath::Abs(FloatingPointValue) <= MAX_flt);

		case EMovieGraphValueType::Double:
			return UMovieGraphOperatorNode::ParseFloatingPoint(InValue, FloatingPointValue);

		case EMovieGraphValueType::Name:
			return InValue.Len() < NAME_SIZE;

		case EMovieGraphValueType::String:
		case EMovieGraphValueType::Text:
			return true;

		case EMovieGraphValueType::Enum:
			return UMovieGraphOperatorNode::ParseEnum(InValue, Cast<UEnum>(InValueTypeObject), IntegerValue) && (IntegerValue >= MIN_uint8) && (IntegerValue <= MAX_uint8);

		default:
			return false;
		}
	}

	/** Sets a value that IsValidOperandValue() accepted on the container. */
	bool SetOperandContainerValue(UMovieGraphValueContainer* InContainer, const FString& InValue)
	{
		const EMovieGraphValueType ValueType = InContainer->GetValueType();
		int64 IntegerValue = 0;
		double FloatingPointValue = 0.0;
		bool bBoolValue = false;

		switch (ValueType)
		{
		case EMovieGraphValueType::Bool:
			return UMovieGraphOperatorNode::ParseBool(InValue, bBoolValue) && InContainer->SetValueBool(bBoolValue);

		case EMovieGraphValueType::Byte:
			return UMovieGraphOperatorNode::ParseInteger(InValue, IntegerValue) && InContainer->SetValueByte(static_cast<uint8>(IntegerValue));

		case EMovieGraphValueType::Int32:
			return UMovieGraphOperatorNode::ParseInteger(InValue, IntegerValue) && InContainer->SetValueInt32(static_cast<int32>(IntegerValue));

		case EMovieGraphValueType::Int64:
			return UMovieGraphOperatorNode::ParseInteger(InValue, IntegerValue) && InContainer->SetValueInt64(IntegerValue);

		case EMovieGraphValueType::Float:
			return UMovieGraphOperatorNode::ParseFloatingPoint(InValue, FloatingPointValue) && InContainer->SetValueFloat(static_cast<float>(FloatingPointValue));

		case EMovieGraphValueType::Double:
			return UMovieGraphOperatorNode::ParseFloatingPoint(InValue, FloatingPointValue) && InContainer->SetValueDouble(FloatingPointValue);

		case EMovieGraphValueType::Name:
			return InContainer->SetValueName(FName(InValue));

		case EMovieGraphValueType::String:
			return InContainer->SetValueString(InValue);

		case EMovieGraphValueType::Text:
			return InContainer->SetValueText(FText::FromString(InValue));

		case EMovieGraphValueType::Enum:
			{
				const UEnum* Enum = Cast<UEnum>(InContainer->GetValueTypeObject());
				return UMovieGraphOperatorNode::ParseEnum(InValue, Enum, IntegerValue) && InContainer->SetValueEnum(static_cast<uint8>(IntegerValue), Enum);
			}

		default:
			return false;
		}
	}
}

TArray<FMovieGraphPinProperties> UMovieGraphOperatorNode::GetInputPinProperties() const
{
	TArray<FMovieGraphPinProperties> Properties;
	// CDOs have no operand containers, but the creation menu still needs their default pin types.
	const int32 NumOperands = HasAnyFlags(RF_ClassDefaultObject) ? GetMinNumOperands() : Operands.Num();
	Properties.Reserve(NumOperands);

	for (int32 Index = 0; Index < NumOperands; ++Index)
	{
		constexpr bool bAllowMultipleConnections = false;
		Properties.Add(FMovieGraphPinProperties(GetOperandPinNameForIndex(Index), GetOperandValueType(Index), GetOperandValueTypeObject(Index), bAllowMultipleConnections));
	}

	return Properties;
}

TArray<FMovieGraphPinProperties> UMovieGraphOperatorNode::GetOutputPinProperties() const
{
	TArray<FMovieGraphPinProperties> Properties;

	constexpr bool bAllowMultipleConnections = false;
	Properties.Add(FMovieGraphPinProperties(ResultPinName, GetResultValueType(), nullptr, bAllowMultipleConnections));

	return Properties;
}

bool UMovieGraphOperatorNode::ResolveValueForOutputPin(const FName& InPinName, const FMovieGraphEvaluationContext& InContext, FString& OutResolvedValue) const
{
	if (InPinName != ResultPinName)
	{
		return false;
	}

	// Evaluate() can assume the number of inputs is valid, but loaded or pasted data isn't guaranteed to have a valid count
	if ((Operands.Num() < GetMinNumOperands()) || (Operands.Num() > GetMaxNumOperands()))
	{
		UE_LOGF(LogMovieRenderPipeline, Warning, "Operator node '%ls' has %d inputs, but needs between %d and %d. The node's result will not be resolved.",
			*GetName(), Operands.Num(), GetMinNumOperands(), GetMaxNumOperands());
		return false;
	}

	if (InContext.ValueResolutionStack.ContainsByPredicate([this, &InContext](const FMovieGraphValueResolutionEntry& InEntry)
	{
		return (InEntry.Node == this) && (InEntry.SubgraphStack == InContext.SubgraphStack);
	}))
	{
		UE_LOGF(LogMovieRenderPipeline, Warning, "The inputs of operator node '%ls' are connected in a loop that leads back to the node itself. The node's result will not be resolved.", *GetName());
		return false;
	}

	// Operands are resolved in the graph that this node lives in (the subgraph stack in InContext), with this node on the resolution stack
	FMovieGraphEvaluationContext OperandContext;
	OperandContext.UserContext = InContext.UserContext;
	OperandContext.SubgraphStack = InContext.SubgraphStack;
	OperandContext.ValueResolutionStack.Reserve(InContext.ValueResolutionStack.Num() + 1);
	OperandContext.ValueResolutionStack.Append(InContext.ValueResolutionStack);
	FMovieGraphValueResolutionEntry& ResolutionEntry = OperandContext.ValueResolutionStack.AddDefaulted_GetRef();
	ResolutionEntry.Node = this;
	ResolutionEntry.SubgraphStack = InContext.SubgraphStack;

	TArray<FString, TInlineAllocator<4>> OperandValues;
	OperandValues.SetNum(Operands.Num());

	for (int32 Index = 0; Index < Operands.Num(); ++Index)
	{
		const FName PinName = GetOperandPinNameForIndex(Index);
		const UMovieGraphPin* OperandPin = GetInputPin(PinName, EMovieGraphPinQueryRequirement::BuiltIn);

		if (OperandPin && OperandPin->IsConnected())
		{
			if (!UE::MovieGraph::ResolveInputPinValue(this, PinName, OperandContext, OperandValues[Index]))
			{
				// Only report propagation at the outermost operator, rather than once for every node in a failed chain.
				if (InContext.ValueResolutionStack.IsEmpty())
				{
					UE_LOGF(LogMovieRenderPipeline, Warning, "The value connected to input '%ls' of operator node '%ls' could not be resolved. The node's result will not be resolved.",
						*PinName.ToString(), *GetName());
				}
				return false;
			}
		}
		else if (Operands[Index])
		{
			OperandValues[Index] = Operands[Index]->GetValueSerializedString();
		}
		else
		{
			return false;
		}
	}

	if (!Evaluate(OperandValues, OutResolvedValue))
	{
		if (InContext.ValueResolutionStack.IsEmpty())
		{
			UE_LOGF(LogMovieRenderPipeline, Warning, "Operator node '%ls' could not evaluate its inputs. The node's result will not be resolved.", *GetName());
		}
		return false;
	}

	return true;
}

bool UMovieGraphOperatorNode::CanBeDisabled() const
{
	// A disabled node would silently drop out of the value connection, which would be confusing for a node that computes a value
	return false;
}

bool UMovieGraphOperatorNode::GetCustomPromotionDefaultValue(const FMovieGraphPropertyInfo& InPropertyInfo, FString& OutSerializedValue) const
{
	const int32 OperandIndex = GetOperandIndexForPinName(InPropertyInfo.Name);
	if ((OperandIndex == INDEX_NONE) || !Operands[OperandIndex])
	{
		return Super::GetCustomPromotionDefaultValue(InPropertyInfo, OutSerializedValue);
	}

	OutSerializedValue = Operands[OperandIndex]->GetValueSerializedString();
	return true;
}

void UMovieGraphOperatorNode::PostLoad()
{
	Super::PostLoad();

	EnsureValidOperands();
}

#if WITH_EDITOR
void UMovieGraphOperatorNode::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);

	if (PropertyChangedEvent.GetMemberPropertyName() == GetOperandsPropertyName())
	{
		EnsureValidOperands();
		UpdatePins();
	}

	// The descriptive title shows the input values, and the editor node only rebuilds its title when the node changes
	OnNodeChangedDelegate.Broadcast(this);
}

FText UMovieGraphOperatorNode::GetNodeTitle(const bool bGetDescriptive) const
{
	const FText OperatorName = GetOperatorName();
	if (!bGetDescriptive || Operands.IsEmpty())
	{
		return OperatorName;
	}

	// Only describe the operation if a value set on the node is used; with every input connected, the pins already say it all
	bool bHasUnconnectedOperand = false;
	for (int32 Index = 0; Index < Operands.Num(); ++Index)
	{
		const UMovieGraphPin* OperandPin = GetInputPin(GetOperandPinNameForIndex(Index), EMovieGraphPinQueryRequirement::BuiltIn);
		bHasUnconnectedOperand |= !OperandPin || !OperandPin->IsConnected();
	}

	if (!bHasUnconnectedOperand)
	{
		return OperatorName;
	}

	const FString Symbol = GetOperatorSymbol().ToString();
	FString Description;
	if (Operands.Num() == 1)
	{
		Description = FString::Printf(TEXT("%s %s"), *Symbol, *GetOperandDescriptionForTitle(0));
	}
	else
	{
		const FString Separator = FString::Printf(TEXT(" %s "), *Symbol);
		for (int32 Index = 0; Index < Operands.Num(); ++Index)
		{
			if (Index > 0)
			{
				Description += Separator;
			}
			Description += GetOperandDescriptionForTitle(Index);
		}
	}

	return FText::Format(LOCTEXT("OperatorNode_DescriptiveTitle", "{0}\n{1}"), OperatorName, FText::FromString(Description));
}

FLinearColor UMovieGraphOperatorNode::GetNodeTitleColor() const
{
	static const FLinearColor OperatorNodeColor = FLinearColor(0.266f, 0.266f, 0.266f);
	return OperatorNodeColor;
}

FSlateIcon UMovieGraphOperatorNode::GetIconAndTint(FLinearColor& OutColor) const
{
	static const FSlateIcon OperatorIcon = FSlateIcon(FAppStyle::GetAppStyleSetName(), "GraphEditor.PureFunction_16x");

	OutColor = FLinearColor::White;
	return OperatorIcon;
}

FString UMovieGraphOperatorNode::GetOperandDescriptionForTitle(const int32 InIndex) const
{
	const FName PinName = GetOperandPinNameForIndex(InIndex);
	const UMovieGraphPin* OperandPin = GetInputPin(PinName, EMovieGraphPinQueryRequirement::BuiltIn);
	UMovieGraphValueContainer* Operand = Operands[InIndex];
	if ((OperandPin && OperandPin->IsConnected()) || !Operand)
	{
		return PinName.ToString();
	}

	switch (Operand->GetValueType())
	{
	case EMovieGraphValueType::Bool:
		{
			bool bValue = false;
			return Operand->GetValueBool(bValue) ? LexToString(bValue) : FString();
		}

	case EMovieGraphValueType::Float:
		{
			float Value = 0.f;
			return Operand->GetValueFloat(Value) ? FString::SanitizeFloat(Value) : FString();
		}

	case EMovieGraphValueType::Double:
		{
			double Value = 0.0;
			return Operand->GetValueDouble(Value) ? FString::SanitizeFloat(Value) : FString();
		}

	case EMovieGraphValueType::Name:
	case EMovieGraphValueType::String:
	case EMovieGraphValueType::Text:
		return FString::Printf(TEXT("\"%s\""), *GetOperandValue(InIndex));

	case EMovieGraphValueType::Enum:
		{
			const UEnum* Enum = Cast<UEnum>(Operand->GetValueTypeObject());
			uint8 Value = 0;
			return (Enum && Operand->GetValueEnum(Value, Enum)) ? Enum->GetValueOrBitfieldAsDisplayNameText(Value).ToString() : FString();
		}

	default:
		return Operand->GetValueSerializedString();
	}
}
#endif // WITH_EDITOR

int32 UMovieGraphOperatorNode::GetNumOperands() const
{
	return Operands.Num();
}

int32 UMovieGraphOperatorNode::GetMinNumOperands() const
{
	return 2;
}

int32 UMovieGraphOperatorNode::GetMaxNumOperands() const
{
	return GetMinNumOperands();
}

bool UMovieGraphOperatorNode::HasVariableNumOperands() const
{
	return GetMaxNumOperands() > GetMinNumOperands();
}

void UMovieGraphOperatorNode::SetNumOperands(const int32 InNumOperands)
{
	if (!HasVariableNumOperands())
	{
		if (InNumOperands != Operands.Num())
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("%hs: This node has a fixed number of inputs (%d)."), __FUNCTION__, GetMinNumOperands()));
		}
		return;
	}

	if ((InNumOperands < GetMinNumOperands()) || (InNumOperands > GetMaxNumOperands()))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("%hs: The number of inputs must be between %d and %d, but %d was requested."),
			__FUNCTION__, GetMinNumOperands(), GetMaxNumOperands(), InNumOperands));
		return;
	}

	SetNumOperandsInternal(InNumOperands);
}

void UMovieGraphOperatorNode::AddOperand()
{
	if (!HasVariableNumOperands())
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("%hs: This node has a fixed number of inputs (%d)."), __FUNCTION__, GetMinNumOperands()));
		return;
	}

	if (Operands.Num() >= GetMaxNumOperands())
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("%hs: The node can't have more than %d inputs."), __FUNCTION__, GetMaxNumOperands()));
		return;
	}

	SetNumOperandsInternal(Operands.Num() + 1);
}

void UMovieGraphOperatorNode::RemoveOperand(const int32 InIndex)
{
	if (!Operands.IsValidIndex(InIndex))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("%hs: %d is not a valid input index; the node has %d inputs."), __FUNCTION__, InIndex, Operands.Num()));
		return;
	}

	if (!HasVariableNumOperands())
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("%hs: This node has a fixed number of inputs (%d)."), __FUNCTION__, GetMinNumOperands()));
		return;
	}

	if (Operands.Num() <= GetMinNumOperands())
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("%hs: The node needs at least %d inputs."), __FUNCTION__, GetMinNumOperands()));
		return;
	}

	RemoveOperandInternal(InIndex);
}

FName UMovieGraphOperatorNode::GetOperandPinName(const int32 InIndex) const
{
	return Operands.IsValidIndex(InIndex) ? GetOperandPinNameForIndex(InIndex) : NAME_None;
}

int32 UMovieGraphOperatorNode::GetOperandIndexForPinName(const FName& InPinName) const
{
	for (int32 Index = 0; Index < Operands.Num(); ++Index)
	{
		if (GetOperandPinNameForIndex(Index) == InPinName)
		{
			return Index;
		}
	}

	return INDEX_NONE;
}

void UMovieGraphOperatorNode::SetOperandValue(const int32 InIndex, const FString& InValue)
{
	using namespace UE::MovieGraph::OperatorNode::Private;

	if (!Operands.IsValidIndex(InIndex) || !Operands[InIndex])
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("%hs: %d is not a valid input index; the node has %d inputs."), __FUNCTION__, InIndex, Operands.Num()));
		return;
	}

	UMovieGraphValueContainer* Operand = Operands[InIndex];
	if (!IsValidOperandValue(Operand->GetValueType(), Operand->GetValueTypeObject(), InValue))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("%hs: '%s' is not a valid %s value for input %s."),
			__FUNCTION__, *InValue, *UE::MovieGraph::GetValueTypeName(Operand->GetValueType()), *GetOperandPinNameForIndex(InIndex).ToString()));
		return;
	}

	Modify();
	Operand->Modify();
	SetOperandContainerValue(Operand, InValue);

	// The descriptive title shows the input values
	OnNodeChangedDelegate.Broadcast(this);
}

FString UMovieGraphOperatorNode::GetOperandValue(const int32 InIndex) const
{
	if (!Operands.IsValidIndex(InIndex) || !Operands[InIndex])
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("%hs: %d is not a valid input index; the node has %d inputs."), __FUNCTION__, InIndex, Operands.Num()));
		return FString();
	}

	UMovieGraphValueContainer* Operand = Operands[InIndex];
	switch (Operand->GetValueType())
	{
	case EMovieGraphValueType::Bool:
		{
			bool bValue = false;
			return Operand->GetValueBool(bValue) ? LexToString(bValue) : FString();
		}

	case EMovieGraphValueType::Text:
		{
			FText Value;
			return Operand->GetValueText(Value) ? Value.ToString() : FString();
		}

	case EMovieGraphValueType::Enum:
		{
			const UEnum* Enum = Cast<UEnum>(Operand->GetValueTypeObject());
			uint8 Value = 0;
			return (Enum && Operand->GetValueEnum(Value, Enum)) ? Enum->GetValueOrBitfieldAsString(Value) : FString();
		}

	default:
		return Operand->GetValueSerializedString();
	}
}

const TArray<TObjectPtr<UMovieGraphValueContainer>>& UMovieGraphOperatorNode::GetOperandContainers() const
{
	return Operands;
}

FName UMovieGraphOperatorNode::GetOperandsPropertyName()
{
	return GET_MEMBER_NAME_CHECKED(UMovieGraphOperatorNode, Operands);
}

bool UMovieGraphOperatorNode::ParseBool(const FString& InValue, bool& bOutValue)
{
	return UE::MovieGraph::ParseBool(InValue, bOutValue);
}

bool UMovieGraphOperatorNode::ParseInteger(const FString& InValue, int64& OutValue)
{
	return UE::MovieGraph::ParseInteger(InValue, OutValue);
}

bool UMovieGraphOperatorNode::ParseFloatingPoint(const FString& InValue, double& OutValue)
{
	return UE::MovieGraph::ParseFloatingPoint(InValue, OutValue);
}

FText UMovieGraphOperatorNode::ParseText(const FString& InValue)
{
	return UE::MovieGraph::ParseText(InValue);
}

bool UMovieGraphOperatorNode::ParseEnum(const FString& InValue, const UEnum* InEnum, int64& OutValue)
{
	return UE::MovieGraph::ParseEnum(InValue, InEnum, OutValue);
}

EMovieGraphValueType UMovieGraphOperatorNode::GetOperandValueType(const int32 InIndex) const
{
	return EMovieGraphValueType::Bool;
}

UObject* UMovieGraphOperatorNode::GetOperandValueTypeObject(const int32 InIndex) const
{
	return nullptr;
}

EMovieGraphValueType UMovieGraphOperatorNode::GetResultValueType() const
{
	return EMovieGraphValueType::Bool;
}

FName UMovieGraphOperatorNode::GetOperandPinNameForIndex(const int32 InIndex) const
{
	// Pin names are looked up on every evaluation, so build them once
	static const TArray<FName> LetterPinNames = []()
	{
		TArray<FName> Names;
		for (TCHAR Letter = TEXT('A'); Letter <= TEXT('Z'); ++Letter)
		{
			Names.Add(FName(FString::Chr(Letter)));
		}
		return Names;
	}();

	return LetterPinNames.IsValidIndex(InIndex) ? LetterPinNames[InIndex] : FName(*FString::Printf(TEXT("Input %d"), InIndex));
}

void UMovieGraphOperatorNode::CreateDefaultOperands(const int32 InNumOperands, const EMovieGraphValueType InValueType)
{
	// Like the Select node, the CDO doesn't get operands; it is only used for the node creation menu
	if (HasAnyFlags(RF_ClassDefaultObject))
	{
		return;
	}

	for (int32 Index = 0; Index < InNumOperands; ++Index)
	{
		UMovieGraphValueContainer* Operand = CreateDefaultSubobject<UMovieGraphValueContainer>(*FString::Printf(TEXT("Operand%d"), Index));
		Operand->SetValueType(InValueType);
		Operand->SetPropertyName(GetOperandPinNameForIndex(Index));
		Operands.Add(Operand);
	}
}

void UMovieGraphOperatorNode::SetOperandValueTypes(const EMovieGraphValueType InValueType, UObject* InValueTypeObject)
{
	Modify();

	for (const TObjectPtr<UMovieGraphValueContainer>& Operand : Operands)
	{
		if (Operand)
		{
			Operand->Modify();
			Operand->SetValueType(InValueType, InValueTypeObject);
		}
	}

	UpdatePins();

	if (BreakIncompatibleOperandConnections())
	{
		OnNodeChangedDelegate.Broadcast(this);
	}
}

UMovieGraphValueContainer* UMovieGraphOperatorNode::CreateOperand(const int32 InIndex)
{
	const FName ObjectName = MakeUniqueObjectName(this, UMovieGraphValueContainer::StaticClass(), FName(TEXT("Operand")));
	UMovieGraphValueContainer* Operand = NewObject<UMovieGraphValueContainer>(this, ObjectName, RF_Transactional);
	Operand->SetValueType(GetOperandValueType(InIndex), GetOperandValueTypeObject(InIndex));
	Operand->SetPropertyName(GetOperandPinNameForIndex(InIndex));
	return Operand;
}

void UMovieGraphOperatorNode::SetNumOperandsInternal(const int32 InNumOperands)
{
	if (InNumOperands == Operands.Num())
	{
		return;
	}

	Modify();

	while (Operands.Num() > InNumOperands)
	{
		RemoveOperandInternal(Operands.Num() - 1);
	}

	if (Operands.Num() < InNumOperands)
	{
		while (Operands.Num() < InNumOperands)
		{
			Operands.Add(CreateOperand(Operands.Num()));
		}

		UpdatePins();
	}
}

void UMovieGraphOperatorNode::RemoveOperandInternal(const int32 InIndex)
{
	Modify();

	// Shift the values down instead of removing the container at InIndex. The first operands are default subobjects, and removing one from the
	// array would leave the constructor to recreate an orphaned copy on load. The last operand is never a default subobject here because nodes
	// are created with their minimum number of operands.
	for (int32 Index = InIndex; Index < Operands.Num() - 1; ++Index)
	{
		if (Operands[Index] && Operands[Index + 1])
		{
			Operands[Index]->Modify();
			Operands[Index]->SetValueSerializedString(Operands[Index + 1]->GetValueSerializedString());
		}
	}
	Operands.Pop();

	// The pins, on the other hand, move with their operands so that their connections follow: the removed operand's pin goes away, and the pins
	// after it are renamed to their new places.
	if (UMovieGraphPin* RemovedPin = GetInputPin(GetOperandPinNameForIndex(InIndex), EMovieGraphPinQueryRequirement::BuiltIn))
	{
		RemovedPin->BreakAllEdges();
		InputPins.Remove(RemovedPin);
	}

	for (int32 Index = InIndex; Index < Operands.Num(); ++Index)
	{
		if (UMovieGraphPin* OperandPin = GetInputPin(GetOperandPinNameForIndex(Index + 1), EMovieGraphPinQueryRequirement::BuiltIn))
		{
			OperandPin->Modify();
			OperandPin->Properties.Label = GetOperandPinNameForIndex(Index);
		}
	}

	UpdatePins();

	// UpdatePins() only notifies listeners if it had to change the pins, and the pins were already brought up to date above
	OnNodeChangedDelegate.Broadcast(this);
}

void UMovieGraphOperatorNode::EnsureValidOperands()
{
	for (int32 Index = 0; Index < Operands.Num(); ++Index)
	{
		if (!Operands[Index])
		{
			Operands[Index] = CreateOperand(Index);
		}
	}
}

bool UMovieGraphOperatorNode::BreakIncompatibleOperandConnections()
{
	bool bBrokeConnections = false;

	for (int32 Index = 0; Index < Operands.Num(); ++Index)
	{
		UMovieGraphPin* OperandPin = GetInputPin(GetOperandPinNameForIndex(Index), EMovieGraphPinQueryRequirement::BuiltIn);
		if (!OperandPin)
		{
			continue;
		}

		for (UMovieGraphPin* ConnectedPin : OperandPin->GetAllConnectedPins())
		{
			const bool bIsCompatible = ConnectedPin
				&& (ConnectedPin->Properties.bIsWildcard
					|| (!ConnectedPin->Properties.bIsBranch
						&& OperandPin->IsTypeCompatibleWith(ConnectedPin)
						&& (OperandPin->Properties.TypeObject == ConnectedPin->Properties.TypeObject)));

			if (ConnectedPin && !bIsCompatible)
			{
				bBrokeConnections |= OperandPin->BreakEdgeTo(ConnectedPin);
			}
		}
	}

	return bBrokeConnections;
}

#undef LOCTEXT_NAMESPACE
