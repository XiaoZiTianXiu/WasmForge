// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "BindableValue/UAFFunctionCall.h"
#include "PropertyBindingPath.h"
#include "Variables/AnimNextVariableReference.h"

#include "UAFPropertyBinding.generated.h"

/**
 * Describes how to source a bound property value.
 */
UENUM()
enum class EUAFBindingSourceType : uint8
{
	/** Direct UAF variable (top-level, with type-match or type-promotion). */
	Variable,

	/** A dot-separated path into a struct-type UAF variable. */
	SubProperty,

	/** A RigVM function whose return value is used. */
	Function,
};

/**
 * Describes the source side of a property binding: where to read a value from at runtime.
 * The target is implicit — determined by which FBindableXxx member holds this struct.
 */
USTRUCT()
struct FUAFPropertyBinding
{
	GENERATED_BODY()

	/**
	 * The UAF variable to read from.
	 * Used when SourceType is Variable or SubProperty.
	 */
	UPROPERTY(EditAnywhere, Category = "Binding")
	FAnimNextVariableReference SourceVariable;

	/**
	 * Dot-separated path into the struct variable to the leaf property.
	 * Used only when SourceType is SubProperty.
	 */
	UPROPERTY(EditAnywhere, Category = "Binding")
	FPropertyBindingPath SubPropertyPath;

	/**
	 * The RigVM function whose return value is used, and the values for its inputs.
	 * Used only when SourceType is Function.
	 */
	UPROPERTY(EditAnywhere, Category = "Binding")
	FUAFFunctionCall FunctionCall;

	/** How to source the bound value. */
	UPROPERTY(EditAnywhere, Category = "Binding")
	EUAFBindingSourceType SourceType = EUAFBindingSourceType::Variable;

#if WITH_EDITORONLY_DATA
	UPROPERTY(meta = (SkipBindingTraversal))
	FAnimNextFunctionReference SourceFunction_DEPRECATED;

	void PostSerialize(const FArchive& Ar);

	// Imports with deprecated properties included, so text saved before FunctionCall existed still loads its function.
	bool ImportTextItem(const TCHAR*& Buffer, int32 PortFlags, UObject* Parent, FOutputDevice* ErrorText);
#endif

#if WITH_EDITOR
	bool operator==(const FUAFPropertyBinding& Other) const
	{
		if  (SourceType == Other.SourceType)
		{
			switch (SourceType)
			{
			case EUAFBindingSourceType::Variable:
				return SourceVariable == Other.SourceVariable;
			case EUAFBindingSourceType::SubProperty:
				return SourceVariable == Other.SourceVariable && SubPropertyPath == Other.SubPropertyPath;
			case EUAFBindingSourceType::Function:
				return FunctionCall == Other.FunctionCall;
			}
		}
	
		return false;
	}

	// Human-readable label for the source: the function's debug name, or the variable name with any sub-property path appended.
	FString GetSourceLabel() const
	{
		if (SourceType == EUAFBindingSourceType::Function)
		{
			return FunctionCall.GetDebugName();
		}

		FString Label = SourceVariable.GetName().ToString();
		if (SubPropertyPath.NumSegments() > 0)
		{
			Label += TEXT(".") + SubPropertyPath.ToString();
		}

		return Label;
	}

	// The object owning this binding's source: the function's or variable/sub-property's asset, or null.
	const UObject* GetSourceObject() const
	{
		switch (SourceType)
		{
		case EUAFBindingSourceType::Function:
			{
				return FunctionCall.GetObject().Get();
			}
		case EUAFBindingSourceType::Variable:
		case EUAFBindingSourceType::SubProperty:
			{
				return SourceVariable.GetObject().Get();
			}
		}
		
		return nullptr;
	}
#endif

private:
#if WITH_EDITORONLY_DATA
	void UpgradeDeprecatedFunction();
#endif
};

#if WITH_EDITORONLY_DATA
template<>
struct TStructOpsTypeTraits<FUAFPropertyBinding> : public TStructOpsTypeTraitsBase2<FUAFPropertyBinding>
{
	enum
	{
		WithPostSerialize = true,
		WithImportTextItem = true,
	};
};
#endif
