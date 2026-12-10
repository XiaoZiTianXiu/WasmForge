// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AnimNextFunctionReference.h"
#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "StructUtils/InstancedStruct.h"
#include "UObject/NameTypes.h"

#include "UAFFunctionCall.generated.h"

class UObject;
struct FBindableValueBase;
struct FUAFAssetInstance;
struct FUAFScriptComponent;

namespace UE::UAF
{
	struct FFunctionArg;
}

namespace UE::UAF::Editor
{
	class FUAFFunctionArgumentCustomization;
	class FUAFFunctionCallCustomization;
}

// A value for one of a function's inputs.
USTRUCT()
struct FUAFFunctionArgument
{
	GENERATED_BODY()

	FUAFFunctionArgument() = default;

	// InValue must hold a bindable whose value converts to the type of the input called InName, as a variable's value would.
	FUAFFunctionArgument(FName InName, TInstancedStruct<FBindableValueBase> InValue);

	[[nodiscard]] FName GetName() const;

	[[nodiscard]] const TInstancedStruct<FBindableValueBase>& GetValue() const;

#if WITH_EDITOR
	bool operator==(const FUAFFunctionArgument& Other) const
	{
		return Name == Other.Name && Value == Other.Value;
	}
#endif

private:
	friend class UE::UAF::Editor::FUAFFunctionArgumentCustomization;

	// The name of the function input this argument supplies.
	UPROPERTY()
	FName Name;

	// A bindable, so the value can be a constant or come from a variable or another function call.
	// The input's type decides the bindable's type, so the details panel must not offer to change it.
	UPROPERTY(EditAnywhere, Category = "Function", meta = (StructTypeConst))
	TInstancedStruct<FBindableValueBase> Value;
};

// A RigVM function to call and the values for its inputs.
USTRUCT()
struct FUAFFunctionCall
{
	GENERATED_BODY()

	// The most function calls that can evaluate at once on one thread, counting nested and re-entrant calls.
	static constexpr int32 MaxCallDepth = 8;

	FUAFFunctionCall() = default;

	// InArguments must have one argument for each of the function's inputs.
	explicit FUAFFunctionCall(const FAnimNextFunctionReference& InFunction, TArray<FUAFFunctionArgument> InArguments = {});

	[[nodiscard]] bool IsNone() const;

	[[nodiscard]] TObjectPtr<const UObject> GetObject() const;

	[[nodiscard]] FString GetDebugName() const;

	[[nodiscard]] const FAnimNextFunctionReference& GetFunction() const;

	[[nodiscard]] TConstArrayView<FUAFFunctionArgument> GetArguments() const;

	// Resolves every argument against InArgumentInstance, then calls the function through InScriptComponent, which converts each value into its input's type.
	// InOutputs receive the function's outputs, and a single output named NAME_None receives its only output.
	// Returns false when there is no function, an argument can't be resolved or converted, the call fails, or nested calls go deeper than MaxCallDepth.
	// Going deeper than MaxCallDepth also makes every enclosing call fail.
	UAF_API bool Call(FUAFAssetInstance& InArgumentInstance, FUAFScriptComponent& InScriptComponent, TArrayView<UE::UAF::FFunctionArg> InOutputs) const;

#if WITH_EDITOR
	bool operator==(const FUAFFunctionCall& Other) const
	{
		return Function == Other.Function && Arguments == Other.Arguments;
	}
#endif

private:
	friend class UE::UAF::Editor::FUAFFunctionCallCustomization;

	// The function to call.
	UPROPERTY(EditAnywhere, Category = "Function")
	FAnimNextFunctionReference Function;

	// The values for the function's inputs, matched to them by name.
	UPROPERTY(EditAnywhere, EditFixedSize, Category = "Function", meta = (EditFixedOrder))
	TArray<FUAFFunctionArgument> Arguments;
};

inline FUAFFunctionArgument::FUAFFunctionArgument(FName InName, TInstancedStruct<FBindableValueBase> InValue)
	: Name(InName)
	, Value(MoveTemp(InValue))
{
}

inline FName FUAFFunctionArgument::GetName() const
{
	return Name;
}

inline const TInstancedStruct<FBindableValueBase>& FUAFFunctionArgument::GetValue() const
{
	return Value;
}

inline FUAFFunctionCall::FUAFFunctionCall(const FAnimNextFunctionReference& InFunction, TArray<FUAFFunctionArgument> InArguments)
	: Function(InFunction)
	, Arguments(MoveTemp(InArguments))
{
}

inline bool FUAFFunctionCall::IsNone() const
{
	return Function.IsNone();
}

inline TObjectPtr<const UObject> FUAFFunctionCall::GetObject() const
{
	return Function.GetObject();
}

inline FString FUAFFunctionCall::GetDebugName() const
{
	return Function.GetDebugName();
}

inline const FAnimNextFunctionReference& FUAFFunctionCall::GetFunction() const
{
	return Function;
}

inline TConstArrayView<FUAFFunctionArgument> FUAFFunctionCall::GetArguments() const
{
	return Arguments;
}
