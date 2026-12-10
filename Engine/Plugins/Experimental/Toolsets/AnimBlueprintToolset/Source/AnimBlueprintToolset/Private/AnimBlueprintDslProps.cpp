// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimBlueprintDslProps.h"

#include "AnimBlueprintDslErrorCodes.h"
#include "Animation/AnimNodeBase.h"
#include "GraphDsl/DslFormatter.h"
#include "GraphDsl/DslValueForms.h"
#include "GraphDsl/GraphDslLowerKit.h"
#include "GraphDsl/GraphDslPropertyCodec.h"
#include "UObject/UnrealType.h"

namespace UE::GraphDsl::AnimBlueprintDsl::Props
{
	namespace
	{
		bool IsPoseLinkProperty(const FProperty* Property)
		{
			const FStructProperty* StructProperty = CastField<FStructProperty>(Property);
			if (const FArrayProperty* ArrayProperty = CastField<FArrayProperty>(Property))
			{
				StructProperty = CastField<FStructProperty>(ArrayProperty->Inner);
			}
			return StructProperty != nullptr && StructProperty->Struct->IsChildOf(FPoseLinkBase::StaticStruct());
		}
	}

	bool ParseKeywordPairs(const FDslForm& Form, int32 First, TArray<FKeywordPair>& OutPairs,
		FDiagnostics& Diagnostics, const FString& Context, TArray<const FDslForm*>* OutChildren)
	{
		OutPairs.Reset();
		bool bOk = true;
		for (int32 Index = First; Index < Form.Items.Num(); ++Index)
		{
			const FDslForm& Key = Form.Items[Index];
			if (!Key.IsKeyword())
			{
				if (OutChildren != nullptr && Key.Kind == EDslFormKind::List)
				{
					OutChildren->Add(&Key);
					continue;
				}
				Diagnostics.Add(ErrorCodes::MalformedArguments, EGraphDslErrorKind::BadArgs,
					FString::Printf(TEXT("expected a :`Name` keyword, found %s. Node arguments are :`Pin` value and :`Property` value pairs."),
						*DescribeForm(Key)), Context, Key.Line);
				bOk = false;
				continue;
			}
			if (Index + 1 >= Form.Items.Num())
			{
				Diagnostics.Add(ErrorCodes::MalformedArguments, EGraphDslErrorKind::BadArgs,
					FString::Printf(TEXT("keyword %s has no value."), *Key.StringValue), Context, Key.Line);
				bOk = false;
				continue;
			}
			// Metadata pairs such as :!pos are consumed by the caller.
			if (!Key.IsMetaKeyword())
			{
				// A keyword names a pin or a property, which is looked up as a name.
				if (CheckNameLength(Key.KeywordBody(), 0, TEXT("a keyword"), Diagnostics, Context, Key.Line))
				{
					OutPairs.Add(FKeywordPair{ Key.KeywordBody(), &Form.Items[Index + 1], Key.Line });
				}
				else
				{
					bOk = false;
				}
			}
			++Index;
		}
		return bOk;
	}

	bool IsDialectProperty(const FProperty* Property)
	{
		constexpr EPropertyFlags Excluded = CPF_Transient | CPF_Deprecated | CPF_DisableEditOnInstance;
		return Property->HasAnyPropertyFlags(CPF_Edit)
			&& !Property->HasAnyPropertyFlags(Excluded)
			&& !IsPoseLinkProperty(Property)
			&& Property->ArrayDim == 1;
	}

	TArray<const FProperty*> DialectProperties(const UStruct* Struct, const TSet<FName>& Skip)
	{
		TArray<const FProperty*> Result;
		for (TFieldIterator<FProperty> It(Struct, EFieldIteratorFlags::IncludeSuper); It; ++It)
		{
			const FProperty* Property = *It;
			if (IsDialectProperty(Property) && !Skip.Contains(Property->GetFName()))
			{
				Result.Add(Property);
			}
		}
		return Result;
	}

	void Read(const FPropertyTarget& Target, const TSet<FName>& Skip, TArray<FDslForm>& OutItems,
		FDiagnostics& Diagnostics, const FString& Context)
	{
		for (const FProperty* Property : DialectProperties(Target.Struct, Skip))
		{
			const void* ValuePtr = Property->ContainerPtrToValuePtr<void>(Target.Instance);
			const void* DefaultPtr = Target.Defaults != nullptr ? Property->ContainerPtrToValuePtr<void>(Target.Defaults) : nullptr;
			FDslForm Value;
			FString Reason;
			switch (UE::GraphDsl::Props::ReadPropertyValue(Property, ValuePtr, DefaultPtr, Value, Reason))
			{
			case UE::GraphDsl::Props::EReadResult::AtDefault:
				break;
			case UE::GraphDsl::Props::EReadResult::Value:
				OutItems.Add(Values::KeywordName(Property->GetName()));
				OutItems.Add(MoveTemp(Value));
				break;
			case UE::GraphDsl::Props::EReadResult::Unsupported:
				Diagnostics.Add(ErrorCodes::ValueNotRepresentable, EGraphDslErrorKind::Internal,
					FString::Printf(TEXT("property '%s' (%s) has a value the DSL cannot spell%s%s."),
						*Property->GetName(), *Property->GetCPPType(), Reason.IsEmpty() ? TEXT("") : TEXT(": "), *Reason),
					Context);
				break;
			}
		}
	}

	void Write(const FPropertyTarget& Target, const TSet<FName>& Skip, const TArray<FKeywordPair>& Pairs,
		TArray<FKeywordPair>& OutUnmatched, FDiagnostics& Diagnostics, const FString& Context)
	{
		const TArray<const FProperty*> Properties = DialectProperties(Target.Struct, Skip);
		TSet<const FProperty*> Written;

		for (const FKeywordPair& Pair : Pairs)
		{
			const FProperty* const* Found = Properties.FindByPredicate([&Pair](const FProperty* Candidate)
			{
				return Candidate->GetName().Equals(Pair.Key, ESearchCase::CaseSensitive);
			});
			if (Found == nullptr)
			{
				OutUnmatched.Add(Pair);
				continue;
			}
			const FProperty* Property = *Found;
			void* ValuePtr = Property->ContainerPtrToValuePtr<void>(Target.Instance);
			FString Error;
			if (!UE::GraphDsl::Props::WritePropertyValue(const_cast<FProperty*>(Property), ValuePtr, *Pair.Value, Error, nullptr, Target.Owner))
			{
				Diagnostics.Add(ErrorCodes::PinValueRejected, EGraphDslErrorKind::ApplyFailed,
					FString::Printf(TEXT("property '%s' rejected the value: %s"), *Property->GetName(), *Error), Context, Pair.Line);
			}
			Written.Add(Property);
		}

		// Omitted properties return to their defaults so the written text fully describes the node.
		if (Target.Defaults != nullptr)
		{
			for (const FProperty* Property : Properties)
			{
				if (!Written.Contains(Property))
				{
					Property->CopyCompleteValue(Property->ContainerPtrToValuePtr<void>(Target.Instance),
						Property->ContainerPtrToValuePtr<void>(Target.Defaults));
				}
			}
		}
	}
}
