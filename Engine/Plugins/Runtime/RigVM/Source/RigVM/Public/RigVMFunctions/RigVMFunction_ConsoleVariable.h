// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "RigVMCore/RigVMStruct.h"

#include "RigVMFunction_ConsoleVariable.generated.h"

class IConsoleVariable;
struct FRigVMExecuteContext;

USTRUCT()
struct FRigVMFunction_GetConsoleVariableWorkData
{
	GENERATED_BODY()

	// The console variable resolved for CachedName, or nullptr when nothing has been cached yet.
	const IConsoleVariable* Variable = nullptr;

	// The name Variable was resolved for. A mismatch with the input Name forces a re-lookup.
	FName CachedName;
};

USTRUCT(meta = (Abstract, Category = "ConsoleVariable", NodeColor = "0.05 0.25 0.25", Keywords = "CVar,Console,Variable"))
struct FRigVMFunction_GetConsoleVariableBase : public FRigVMStruct
{
	GENERATED_BODY()

	virtual void Execute() {}

	// The name of the console variable to read
	UPROPERTY(meta = (Input))
	FName Name;

	UPROPERTY(transient)
	FRigVMFunction_GetConsoleVariableWorkData WorkData;

protected:
	static const IConsoleVariable* FindConsoleVariable(const FRigVMExecuteContext& InExecuteContext, const FName InName, FRigVMFunction_GetConsoleVariableWorkData& InOutWorkData);
};

USTRUCT(meta = (DisplayName = "Get Console Variable Bool", TemplateName = "GetConsoleVariable", Varying))
struct FRigVMFunction_GetConsoleVariableBool : public FRigVMFunction_GetConsoleVariableBase
{
	GENERATED_BODY()

	RIGVM_METHOD()
	RIGVM_API virtual void Execute() override;

	UPROPERTY(meta = (Output))
	bool Value = false;
};

USTRUCT(meta = (DisplayName = "Get Console Variable Integer", TemplateName = "GetConsoleVariable", Varying))
struct FRigVMFunction_GetConsoleVariableInt : public FRigVMFunction_GetConsoleVariableBase
{
	GENERATED_BODY()

	RIGVM_METHOD()
	RIGVM_API virtual void Execute() override;

	UPROPERTY(meta = (Output))
	int32 Value = 0;
};

USTRUCT(meta = (DisplayName = "Get Console Variable Float", TemplateName = "GetConsoleVariable", Varying))
struct FRigVMFunction_GetConsoleVariableFloat : public FRigVMFunction_GetConsoleVariableBase
{
	GENERATED_BODY()

	RIGVM_METHOD()
	RIGVM_API virtual void Execute() override;

	UPROPERTY(meta = (Output))
	float Value = 0.0f;
};

USTRUCT(meta = (DisplayName = "Get Console Variable String", TemplateName = "GetConsoleVariable", Varying))
struct FRigVMFunction_GetConsoleVariableString : public FRigVMFunction_GetConsoleVariableBase
{
	GENERATED_BODY()

	RIGVM_METHOD()
	RIGVM_API virtual void Execute() override;

	UPROPERTY(meta = (Output))
	FString Value;
};
