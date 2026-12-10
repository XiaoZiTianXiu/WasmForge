// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Graph/Nodes/MovieGraphComparisonNodes.h"

#include "Graph/MovieGraphPin.h"
#include "Internationalization/Text.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Math/UnrealMathUtility.h"
#include "UObject/Class.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MovieGraphComparisonNodes)

#define LOCTEXT_NAMESPACE "MovieGraphNodes"

namespace UE::MovieGraph::ComparisonNodes::Private
{
	template <typename T>
	EMovieGraphComparisonResult Order(const T InA, const T InB)
	{
		if (InA < InB)
		{
			return EMovieGraphComparisonResult::Less;
		}

		return (InB < InA) ? EMovieGraphComparisonResult::Greater : EMovieGraphComparisonResult::Equal;
	}

	EMovieGraphComparisonResult EqualOrUnordered(const bool bIsEqual)
	{
		return bIsEqual ? EMovieGraphComparisonResult::Equal : EMovieGraphComparisonResult::Unordered;
	}
}

#if WITH_EDITOR
FText UMovieGraphComparisonNode::GetMenuCategory() const
{
	static const FText Category = LOCTEXT("NodeCategory_ComparisonOperators", "Operators|Comparison");
	return Category;
}

TArray<TPair<FName, UClass*>> UMovieGraphComparisonNode::GetHiddenProperties() const
{
	TArray<TPair<FName, UClass*>> HiddenProperties = Super::GetHiddenProperties();

	// Ordering nodes only compare numbers, and compare them exactly
	if (!IsEqualityComparison())
	{
		HiddenProperties.Emplace(GET_MEMBER_NAME_CHECKED(UMovieGraphComparisonNode, bCaseSensitive), UMovieGraphComparisonNode::StaticClass());
		HiddenProperties.Emplace(GET_MEMBER_NAME_CHECKED(UMovieGraphComparisonNode, ErrorTolerance), UMovieGraphComparisonNode::StaticClass());
	}

	return HiddenProperties;
}
#endif // WITH_EDITOR

void UMovieGraphComparisonNode::SetDataType(const EMovieGraphValueType InValueType, UObject* InValueTypeObject)
{
	if (!IsDataTypeSupported(InValueType))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("%hs: The %s node does not support the %s type."),
			__FUNCTION__, *GetClass()->GetName(), *StaticEnum<EMovieGraphValueType>()->GetNameStringByValue(static_cast<int64>(InValueType))));
		return;
	}

	if ((InValueType == EMovieGraphValueType::Enum) && !Cast<UEnum>(InValueTypeObject))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("%hs: The Enum type requires an enum as the value type object."), __FUNCTION__));
		return;
	}

	if ((InValueType != EMovieGraphValueType::Enum) && InValueTypeObject)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("%hs: Only the Enum type uses a value type object, but '%s' was provided."), __FUNCTION__, *InValueTypeObject->GetName()));
		return;
	}

	if ((InValueType == DataType) && (InValueTypeObject == DataTypeObject))
	{
		return;
	}

	Modify();
	DataType = InValueType;
	DataTypeObject = InValueTypeObject;

	SetOperandValueTypes(InValueType, InValueTypeObject);
}

bool UMovieGraphComparisonNode::CanAdoptPinType(const UMovieGraphPin* InPin) const
{
	return InPin
		&& InPin->IsOutputPin()
		&& !InPin->Properties.bIsBranch
		&& IsDataTypeSupported(InPin->Properties.Type)
		&& ((InPin->Properties.Type != EMovieGraphValueType::Enum) || Cast<UEnum>(InPin->Properties.TypeObject));
}

bool UMovieGraphComparisonNode::AdoptPinType(const UMovieGraphPin* InPin)
{
	if (!CanAdoptPinType(InPin))
	{
		return false;
	}

	// SetDataType() only accepts a value type object for Enum
	UObject* TypeObject = (InPin->Properties.Type == EMovieGraphValueType::Enum) ? const_cast<UObject*>(InPin->Properties.TypeObject.Get()) : nullptr;
	SetDataType(InPin->Properties.Type, TypeObject);
	return true;
}

EMovieGraphValueType UMovieGraphComparisonNode::GetDataType() const
{
	return DataType;
}

UObject* UMovieGraphComparisonNode::GetDataTypeObject() const
{
	return DataTypeObject;
}

bool UMovieGraphComparisonNode::IsDataTypeSupported(const EMovieGraphValueType InValueType) const
{
	switch (InValueType)
	{
	case EMovieGraphValueType::Byte:
	case EMovieGraphValueType::Int32:
	case EMovieGraphValueType::Int64:
	case EMovieGraphValueType::Float:
	case EMovieGraphValueType::Double:
		return true;

	case EMovieGraphValueType::Bool:
	case EMovieGraphValueType::Name:
	case EMovieGraphValueType::String:
	case EMovieGraphValueType::Text:
	case EMovieGraphValueType::Enum:
		return IsEqualityComparison();

	default:
		return false;
	}
}

bool UMovieGraphComparisonNode::Evaluate(TConstArrayView<FString> InOperandValues, FString& OutResult) const
{
	EMovieGraphComparisonResult ComparisonResult = EMovieGraphComparisonResult::Unordered;
	if ((InOperandValues.Num() != 2) || !CompareValues(InOperandValues[0], InOperandValues[1], ComparisonResult))
	{
		return false;
	}

	OutResult = LexToString(IsTrueForComparisonResult(ComparisonResult));
	return true;
}

EMovieGraphValueType UMovieGraphComparisonNode::GetOperandValueType(const int32 InIndex) const
{
	return DataType;
}

UObject* UMovieGraphComparisonNode::GetOperandValueTypeObject(const int32 InIndex) const
{
	return DataTypeObject;
}

bool UMovieGraphComparisonNode::IsEqualityComparison() const
{
	return false;
}

void UMovieGraphComparisonNode::InitializeDataType(const EMovieGraphValueType InValueType)
{
	DataType = InValueType;
	CreateDefaultOperands(GetMinNumOperands(), InValueType);
}

bool UMovieGraphComparisonNode::CompareValues(const FString& InA, const FString& InB, EMovieGraphComparisonResult& OutComparisonResult) const
{
	using namespace UE::MovieGraph::ComparisonNodes::Private;

	switch (DataType)
	{
	case EMovieGraphValueType::Bool:
		{
			bool bA = false;
			bool bB = false;
			if (!ParseBool(InA, bA) || !ParseBool(InB, bB))
			{
				return false;
			}

			OutComparisonResult = EqualOrUnordered(bA == bB);
			return true;
		}

	case EMovieGraphValueType::Byte:
	case EMovieGraphValueType::Int32:
	case EMovieGraphValueType::Int64:
		{
			int64 A = 0;
			int64 B = 0;
			if (!ParseInteger(InA, A) || !ParseInteger(InB, B))
			{
				return false;
			}

			OutComparisonResult = Order(A, B);
			return true;
		}

	case EMovieGraphValueType::Float:
	case EMovieGraphValueType::Double:
		{
			double A = 0.0;
			double B = 0.0;
			if (!ParseFloatingPoint(InA, A) || !ParseFloatingPoint(InB, B))
			{
				return false;
			}

			if (IsEqualityComparison())
			{
				OutComparisonResult = EqualOrUnordered(FMath::Abs(A - B) <= FMath::Max(ErrorTolerance, 0.0));
			}
			else
			{
				OutComparisonResult = Order(A, B);
			}
			return true;
		}

	case EMovieGraphValueType::Name:
		OutComparisonResult = EqualOrUnordered(InA.Equals(InB, ESearchCase::IgnoreCase));
		return true;

	case EMovieGraphValueType::String:
		OutComparisonResult = EqualOrUnordered(InA.Equals(InB, bCaseSensitive ? ESearchCase::CaseSensitive : ESearchCase::IgnoreCase));
		return true;

	case EMovieGraphValueType::Text:
		{
			const FText A = ParseText(InA);
			const FText B = ParseText(InB);
			OutComparisonResult = EqualOrUnordered(bCaseSensitive ? A.EqualTo(B) : A.EqualToCaseIgnored(B));
			return true;
		}

	case EMovieGraphValueType::Enum:
		{
			const UEnum* Enum = Cast<UEnum>(DataTypeObject);
			int64 A = 0;
			int64 B = 0;
			if (!ParseEnum(InA, Enum, A) || !ParseEnum(InB, Enum, B))
			{
				return false;
			}

			OutComparisonResult = EqualOrUnordered(A == B);
			return true;
		}

	default:
		return false;
	}
}

UMovieGraphEqualNode::UMovieGraphEqualNode()
{
	InitializeDataType(EMovieGraphValueType::String);
}

bool UMovieGraphEqualNode::IsEqualityComparison() const
{
	return true;
}

bool UMovieGraphEqualNode::IsTrueForComparisonResult(const EMovieGraphComparisonResult InComparisonResult) const
{
	return InComparisonResult == EMovieGraphComparisonResult::Equal;
}

#if WITH_EDITOR
FText UMovieGraphEqualNode::GetKeywords() const
{
	static const FText Keywords = LOCTEXT("EqualNode_Keywords", "== equal equals is same match compare comparison operator conditional");
	return Keywords;
}

FText UMovieGraphEqualNode::GetOperatorName() const
{
	static const FText Name = LOCTEXT("NodeName_Equal", "Equal (==)");
	return Name;
}

FText UMovieGraphEqualNode::GetOperatorSymbol() const
{
	static const FText Symbol = LOCTEXT("NodeSymbol_Equal", "==");
	return Symbol;
}
#endif

UMovieGraphNotEqualNode::UMovieGraphNotEqualNode()
{
	InitializeDataType(EMovieGraphValueType::String);
}

bool UMovieGraphNotEqualNode::IsEqualityComparison() const
{
	return true;
}

bool UMovieGraphNotEqualNode::IsTrueForComparisonResult(const EMovieGraphComparisonResult InComparisonResult) const
{
	return InComparisonResult != EMovieGraphComparisonResult::Equal;
}

#if WITH_EDITOR
FText UMovieGraphNotEqualNode::GetKeywords() const
{
	static const FText Keywords = LOCTEXT("NotEqualNode_Keywords", "!= not equal different differs compare comparison operator conditional");
	return Keywords;
}

FText UMovieGraphNotEqualNode::GetOperatorName() const
{
	static const FText Name = LOCTEXT("NodeName_NotEqual", "Not Equal (!=)");
	return Name;
}

FText UMovieGraphNotEqualNode::GetOperatorSymbol() const
{
	static const FText Symbol = LOCTEXT("NodeSymbol_NotEqual", "!=");
	return Symbol;
}
#endif

UMovieGraphLessNode::UMovieGraphLessNode()
{
	InitializeDataType(EMovieGraphValueType::Int32);
}

bool UMovieGraphLessNode::IsTrueForComparisonResult(const EMovieGraphComparisonResult InComparisonResult) const
{
	return InComparisonResult == EMovieGraphComparisonResult::Less;
}

#if WITH_EDITOR
FText UMovieGraphLessNode::GetKeywords() const
{
	static const FText Keywords = LOCTEXT("LessNode_Keywords", "< less than smaller below before compare comparison operator conditional");
	return Keywords;
}

FText UMovieGraphLessNode::GetOperatorName() const
{
	static const FText Name = LOCTEXT("NodeName_Less", "Less (<)");
	return Name;
}

FText UMovieGraphLessNode::GetOperatorSymbol() const
{
	static const FText Symbol = LOCTEXT("NodeSymbol_Less", "<");
	return Symbol;
}
#endif

UMovieGraphLessEqualNode::UMovieGraphLessEqualNode()
{
	InitializeDataType(EMovieGraphValueType::Int32);
}

bool UMovieGraphLessEqualNode::IsTrueForComparisonResult(const EMovieGraphComparisonResult InComparisonResult) const
{
	return (InComparisonResult == EMovieGraphComparisonResult::Less) || (InComparisonResult == EMovieGraphComparisonResult::Equal);
}

#if WITH_EDITOR
FText UMovieGraphLessEqualNode::GetKeywords() const
{
	static const FText Keywords = LOCTEXT("LessEqualNode_Keywords", "<= less than or equal at most compare comparison operator conditional");
	return Keywords;
}

FText UMovieGraphLessEqualNode::GetOperatorName() const
{
	static const FText Name = LOCTEXT("NodeName_LessEqual", "Less Equal (<=)");
	return Name;
}

FText UMovieGraphLessEqualNode::GetOperatorSymbol() const
{
	static const FText Symbol = LOCTEXT("NodeSymbol_LessEqual", "<=");
	return Symbol;
}
#endif

UMovieGraphGreaterNode::UMovieGraphGreaterNode()
{
	InitializeDataType(EMovieGraphValueType::Int32);
}

bool UMovieGraphGreaterNode::IsTrueForComparisonResult(const EMovieGraphComparisonResult InComparisonResult) const
{
	return InComparisonResult == EMovieGraphComparisonResult::Greater;
}

#if WITH_EDITOR
FText UMovieGraphGreaterNode::GetKeywords() const
{
	static const FText Keywords = LOCTEXT("GreaterNode_Keywords", "> greater than larger above after compare comparison operator conditional");
	return Keywords;
}

FText UMovieGraphGreaterNode::GetOperatorName() const
{
	static const FText Name = LOCTEXT("NodeName_Greater", "Greater (>)");
	return Name;
}

FText UMovieGraphGreaterNode::GetOperatorSymbol() const
{
	static const FText Symbol = LOCTEXT("NodeSymbol_Greater", ">");
	return Symbol;
}
#endif

UMovieGraphGreaterEqualNode::UMovieGraphGreaterEqualNode()
{
	InitializeDataType(EMovieGraphValueType::Int32);
}

bool UMovieGraphGreaterEqualNode::IsTrueForComparisonResult(const EMovieGraphComparisonResult InComparisonResult) const
{
	return (InComparisonResult == EMovieGraphComparisonResult::Greater) || (InComparisonResult == EMovieGraphComparisonResult::Equal);
}

#if WITH_EDITOR
FText UMovieGraphGreaterEqualNode::GetKeywords() const
{
	static const FText Keywords = LOCTEXT("GreaterEqualNode_Keywords", ">= greater than or equal at least compare comparison operator conditional");
	return Keywords;
}

FText UMovieGraphGreaterEqualNode::GetOperatorName() const
{
	static const FText Name = LOCTEXT("NodeName_GreaterEqual", "Greater Equal (>=)");
	return Name;
}

FText UMovieGraphGreaterEqualNode::GetOperatorSymbol() const
{
	static const FText Symbol = LOCTEXT("NodeSymbol_GreaterEqual", ">=");
	return Symbol;
}
#endif

#undef LOCTEXT_NAMESPACE
