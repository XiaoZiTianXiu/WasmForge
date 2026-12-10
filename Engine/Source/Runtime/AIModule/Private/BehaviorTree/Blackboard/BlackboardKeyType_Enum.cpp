// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "BehaviorTree/Blackboard/BlackboardKeyType_Enum.h"
#include "BehaviorTree/BTNode.h"
#include "UObject/UnrealType.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(BlackboardKeyType_Enum)

#if WITH_EDITOR
#include "Misc/MessageDialog.h"
#include <limits>
#endif // WITH_EDITOR

const UBlackboardKeyType_Enum::FDataType UBlackboardKeyType_Enum::InvalidValue = UBlackboardKeyType_Enum::FDataType(0);

UBlackboardKeyType_Enum::UBlackboardKeyType_Enum(const FObjectInitializer& ObjectInitializer) : Super(ObjectInitializer)
{
	ValueSize = sizeof(FDataType);
	SupportedOp = EBlackboardKeyOperation::Arithmetic;
}

UBlackboardKeyType_Enum::FDataType UBlackboardKeyType_Enum::GetValue(const UBlackboardKeyType_Enum* KeyOb, const uint8* RawData)
{
	return GetValueFromMemory<FDataType>(RawData);
}

bool UBlackboardKeyType_Enum::SetValue(UBlackboardKeyType_Enum* KeyOb, uint8* RawData, const FDataType Value)
{
	return SetValueInMemory<FDataType>(RawData, Value);
}

EBlackboardCompare::Type UBlackboardKeyType_Enum::CompareValues(const UBlackboardComponent& OwnerComp, const uint8* MemoryBlock,
	const UBlackboardKeyType* OtherKeyOb, const uint8* OtherMemoryBlock) const
{
	const FDataType MyValue = GetValue(this, MemoryBlock);
	const FDataType OtherValue = GetValue((UBlackboardKeyType_Enum*)OtherKeyOb, OtherMemoryBlock);

	return (MyValue > OtherValue) ? EBlackboardCompare::Greater :
		(MyValue < OtherValue) ? EBlackboardCompare::Less :
		EBlackboardCompare::Equal;
}

FString UBlackboardKeyType_Enum::DescribeValue(const UBlackboardComponent& OwnerComp, const uint8* RawData) const
{
	return EnumType ? EnumType->GetDisplayNameTextByValue(GetValue(this, RawData)).ToString() : FString("UNKNOWN!");
}

FString UBlackboardKeyType_Enum::DescribeSelf() const
{
	return *GetNameSafe(EnumType);
}

bool UBlackboardKeyType_Enum::IsAllowedByFilter(UBlackboardKeyType* FilterOb) const
{
	UBlackboardKeyType_Enum* FilterEnum = Cast<UBlackboardKeyType_Enum>(FilterOb);
	return (FilterEnum && FilterEnum->EnumType == EnumType);
}

bool UBlackboardKeyType_Enum::TestArithmeticOperation(const UBlackboardComponent& OwnerComp, const uint8* MemoryBlock, EArithmeticKeyOperation::Type Op, int32 OtherIntValue, float OtherFloatValue) const
{
	const FDataType Value = GetValue(this, MemoryBlock);
	switch (Op)
	{
	case EArithmeticKeyOperation::Equal:			return (Value == OtherIntValue);
	case EArithmeticKeyOperation::NotEqual:			return (Value != OtherIntValue);
	case EArithmeticKeyOperation::Less:				return (Value < OtherIntValue);
	case EArithmeticKeyOperation::LessOrEqual:		return (Value <= OtherIntValue);
	case EArithmeticKeyOperation::Greater:			return (Value > OtherIntValue);
	case EArithmeticKeyOperation::GreaterOrEqual:	return (Value >= OtherIntValue);
	default: break;
	}

	return false;
}

FString UBlackboardKeyType_Enum::DescribeArithmeticParam(int32 IntValue, float FloatValue) const
{
	return EnumType ? EnumType->GetDisplayNameTextByValue(IntValue).ToString() : FString("UNKNOWN!");
}

void UBlackboardKeyType_Enum::InitializeMemory(UBlackboardComponent& OwnerComp, uint8* MemoryBlock)
{
	SetValue(this, MemoryBlock, DefaultValue);
}

#if WITH_EDITOR
namespace UE::AI::Private
{
	static void OpenUnsupportedEnumDialog()
	{
		FMessageDialog::Open(EAppMsgType::Ok
			, NSLOCTEXT("BehaviorTree", "Unsupported enumeration"
				, "Specified enumeration contains one or more values outside supported value range for enum keys "
				"and can not be used in the Blackboard. See log for details."));
	}
}

void UBlackboardKeyType_Enum::PostEditChangeProperty(struct FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);

	// logs why EnumType has entries the key cannot hold and clears it; true when it did
	const auto ClearEnumOutOfRange = [this]()
	{
		const TOptional<FString> Reason = EnumType != nullptr ? ValidateEnumRange(EnumType.Get()) : TOptional<FString>();
		if (!Reason)
		{
			return false;
		}
		UE_LOGF(LogBehaviorTree, Error, "%ls", *Reason.GetValue());
		EnumType = nullptr;
		return true;
	};

	const FName PropertyName = PropertyChangedEvent.Property ? PropertyChangedEvent.Property->GetFName() : NAME_None;
	if (PropertyName == GET_MEMBER_NAME_CHECKED(UBlackboardKeyType_Enum, EnumName))
	{
		const UEnum* PreviousEnumType = EnumType.Get();
		EnumType = UClass::TryFindTypeSlow<UEnum>(EnumName, EFindFirstObjectOptions::ExactClass);
		// the default holds a value of the previous enum, which may name no entry of the new one
		if (EnumType != PreviousEnumType)
		{
			DefaultValue = 0;
		}
		if (ClearEnumOutOfRange())
		{
			UE::AI::Private::OpenUnsupportedEnumDialog();
		}
	}
	else if (PropertyName == GET_MEMBER_NAME_CHECKED(UBlackboardKeyType_Enum, EnumType))
	{
		// the default value indexed the previous enum; the details panel resets it the same way
		DefaultValue = 0;
		ClearEnumOutOfRange();
	}

	bIsEnumNameValid = EnumType && !EnumName.IsEmpty();
}

TOptional<FString> UBlackboardKeyType_Enum::ValidateEnumRange(TNotNull<const UEnum*> Enum)
{
	// the names UEnum::ContainsExistingMax looks for; such an entry need not be last
	const int32 MaxIndex = Enum->GetIndexByName(*Enum->GenerateFullEnumName(TEXT("MAX")), EGetByNameFlags::CaseSensitive);
	const int32 PrefixedMaxIndex = Enum->GetIndexByName(*Enum->GenerateFullEnumName(*(Enum->GenerateEnumPrefix() + TEXT("_MAX")))
		, EGetByNameFlags::CaseSensitive);
	FString OutOfRange;
	for (int32 Index = 0; Index < Enum->NumEnums(); Index++)
	{
		if (Index == MaxIndex || Index == PrefixedMaxIndex)
		{
			continue;
		}
		const int64 Value = Enum->GetValueByIndex(Index);
		if (Value < std::numeric_limits<FDataType>::min() || Value > std::numeric_limits<FDataType>::max())
		{
			OutOfRange += FString::Printf(TEXT("%s%s (%s)")
				, OutOfRange.IsEmpty() ? TEXT("") : TEXT(", "), *Enum->GetNameStringByIndex(Index), *LexToString(Value));
		}
	}
	if (OutOfRange.IsEmpty())
	{
		return {};
	}
	return FString::Printf(TEXT("enum '%s' has entries outside the range an Enum key can hold [%d, %d]: %s.")
		, *Enum->GetName(), int32(std::numeric_limits<FDataType>::min()), int32(std::numeric_limits<FDataType>::max()), *OutOfRange);
}

bool UBlackboardKeyType_Enum::ValidateEnum(const UEnum& EnumType)
{
	if (const TOptional<FString> Reason = ValidateEnumRange(&EnumType))
	{
		UE_LOGF(LogBehaviorTree, Error, "%ls", *Reason.GetValue());
		UE::AI::Private::OpenUnsupportedEnumDialog();
		return false;
	}
	return true;
}
#endif // WITH_EDITOR

