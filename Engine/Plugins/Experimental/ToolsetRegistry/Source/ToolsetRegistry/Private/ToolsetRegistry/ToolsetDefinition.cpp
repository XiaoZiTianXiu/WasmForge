// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ToolsetRegistry/ToolsetDefinition.h"
#include "ToolsetRegistry/Module.h"

namespace UE::ToolsetRegistry
{

bool TakesInstanceArgument(const UFunction* Function)
{
	if (!Function || Function->HasAllFunctionFlags(FUNC_Static))
	{
		return false;
	}
	const UClass* OwnerClass = Function->GetOwnerClass();
	const IToolsetProvider* Definition =
		OwnerClass ? Cast<IToolsetProvider>(OwnerClass->GetDefaultObject()) : nullptr;
	return Definition && Definition->UsesInstanceArgument();
}

}

#if WITH_METADATA
namespace UE::ToolsetRegistry
{

TValueOrError<bool, FString> IsFunctionAICallable(const TObjectPtr<const UFunction>& Function)
{
	check(Function);

	static const FName AIIgnoreName(TEXT("AIIgnore"));
	if (Function->HasMetaData(AIIgnoreName))
	{
		return MakeValue<bool>(false);
	}

	if (!Function->HasAllFunctionFlags(FUNC_Static))
	{
		// A non-static tool needs an object to run on, and only a class that opts into instance
		// dispatch or an instance argument has one.
		const UClass* OwnerClass = Function->GetOwnerClass();
		const IToolsetProvider* Definition =
			OwnerClass ? Cast<IToolsetProvider>(OwnerClass->GetDefaultObject()) : nullptr;
		if (!Definition || (!Definition->UsesInstanceDispatch() && !Definition->UsesInstanceArgument()))
		{
			return MakeError<FString>(TEXT(
				"is not static on a class that does not opt into instance dispatch "
				"(UsesInstanceDispatch) or an instance argument (UsesInstanceArgument)"));
		}
		if (Definition->UsesInstanceDispatch() && Definition->UsesInstanceArgument())
		{
			return MakeError<FString>(TEXT(
				"is not static on a class that opts into both UsesInstanceDispatch and UsesInstanceArgument, "
				"which leaves no single object to run it on"));
		}
		// FindPropertyByName matches case-insensitively, as the JSON input does.
		if (Definition->UsesInstanceArgument() && Function->FindPropertyByName(FName(InstanceArgumentName)))
		{
			return MakeError<FString>(FString::Printf(
				TEXT("has a parameter named '%s', which UsesInstanceArgument reserves for the object the tool runs on"),
				InstanceArgumentName));
		}
	}

	if (!IsFunctionMarkedAsTool(Function))
	{
		return MakeError<FString>(TEXT("is not AICallable or AIRuntimeCallable"));
	}
	return MakeValue<bool>(true);
}

bool IsFunctionMarkedAsTool(const TObjectPtr<const UFunction>& Function)
{
	check(Function);
	static const FName AICallableName(TEXT("AICallable"));
	return Function->HasMetaData(AICallableName) || IsFunctionAIRuntimeCallable(Function);
}

bool IsFunctionAIRuntimeCallable(const TObjectPtr<const UFunction>& Function)
{
	check(Function);
	static const FName AIRuntimeCallableName(TEXT("AIRuntimeCallable"));
	return Function->HasMetaData(AIRuntimeCallableName);
}

EToolAccessMode GetFunctionAccessMode(const TObjectPtr<const UFunction>& Function)
{
	check(Function);
	static const FName AIAccessModeName(TEXT("AIAccessMode"));
	if (!Function->HasMetaData(AIAccessModeName))
	{
		return EToolAccessMode::Execute;
	}

	const FString Value = Function->GetMetaData(AIAccessModeName);
	const TOptional<EToolAccessMode> Mode = ParseAccessMode(Value);
	if (!Mode.IsSet())
	{
		UE_LOGF(LogToolsetRegistry, Warning,
			"UFunction '%ls' has meta=(AIAccessMode=\"%ls\") which is not one of "
			"Read/Write/Execute; defaulting to Execute.",
			*Function->GetPathName(), *Value);
		return EToolAccessMode::Execute;
	}
	return Mode.GetValue();
}

}

// Qualified on purpose: unqualified names would resolve back to these same statics.
TValueOrError<bool, FString> UToolsetDefinition::IsFunctionAICallable(
	const TObjectPtr<const UFunction>& Function)
{
	return UE::ToolsetRegistry::IsFunctionAICallable(Function);
}

bool UToolsetDefinition::IsFunctionAIRuntimeCallable(const TObjectPtr<const UFunction>& Function)
{
	return UE::ToolsetRegistry::IsFunctionAIRuntimeCallable(Function);
}

EToolAccessMode UToolsetDefinition::GetFunctionAccessMode(
	const TObjectPtr<const UFunction>& Function)
{
	return UE::ToolsetRegistry::GetFunctionAccessMode(Function);
}
#endif
