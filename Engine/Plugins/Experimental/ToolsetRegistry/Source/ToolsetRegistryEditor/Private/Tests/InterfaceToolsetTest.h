// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/Object.h"
#include "UObject/WeakObjectPtrTemplates.h"

#include "ToolsetCore/ToolsetProvider.h"

#include "InterfaceToolsetTest.generated.h"

// Implements the toolset interface without deriving UToolsetDefinition, which is the case
// derived-class enumeration cannot see and this suite exists to cover.
UCLASS(Hidden)
class UInterfaceOnlyToolset : public UObject, public IToolsetProvider
{
	GENERATED_BODY()

public:

	virtual FString GetToolsetVersion() const override
	{
		return FString(TEXT("9.9"));
	}

	/** Returns a fixed value so the test can tell dispatch happened. */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"))
	static int32 GetInterfaceOnlyValue();
};

// Dispatches its tools on a live instance rather than the CDO. TargetOverride stands in for
// the subsystem lookup a production implementer would do, so the spec controls the lifetime.
UCLASS(Hidden)
class UInstanceDispatchToolset : public UObject, public IToolsetProvider
{
	GENERATED_BODY()

public:

	virtual bool UsesInstanceDispatch() const override
	{
		return true;
	}

	virtual UObject* ResolveToolDispatchTarget() const override
	{
		return TargetOverride.Get();
	}

	/** Bumps CallCount on the dispatch target and returns the new value. */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"))
	int32 Increment();

	// Set by the spec before registering. Static so the CDO, which is what the registry asks,
	// can hand back an instance it does not own.
	static TWeakObjectPtr<UInstanceDispatchToolset> TargetOverride;

	UPROPERTY()
	int32 CallCount = 0;
};

// Non-static tool with UsesInstanceDispatch left at its default. Bake must reject the tool.
UCLASS(Hidden)
class UBadNonStaticToolset : public UObject, public IToolsetProvider
{
	GENERATED_BODY()

public:

	/** Never reachable; the bake rejects it. */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"))
	int32 NotStatic();
};

// Runs its non-static tool on the object each call names through "instance", so several live
// instances can each be the target of a call.
UCLASS(Hidden)
class UInstanceArgumentToolset : public UObject, public IToolsetProvider
{
	GENERATED_BODY()

public:

	virtual bool UsesInstanceArgument() const override
	{
		return true;
	}

	/** Adds Amount to CallCount on the object the call names and returns the new count. */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"))
	int32 Add(int32 Amount);

	/** Returns a fixed value; static, so it takes no "instance". */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"))
	static int32 GetStaticValue();

	UPROPERTY()
	int32 CallCount = 0;
};

// Opts into both UsesInstanceDispatch and UsesInstanceArgument. Bake must reject its non-static tool.
UCLASS(Hidden)
class UBadBothDispatchToolset : public UObject, public IToolsetProvider
{
	GENERATED_BODY()

public:

	virtual bool UsesInstanceDispatch() const override
	{
		return true;
	}

	virtual bool UsesInstanceArgument() const override
	{
		return true;
	}

	/** Never reachable; the bake rejects it. */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"))
	int32 NotStatic();
};

// UsesInstanceArgument with a parameter named like the argument it adds. Bake must reject the
// tool.
UCLASS(Hidden)
class UBadInstanceParamToolset : public UObject, public IToolsetProvider
{
	GENERATED_BODY()

public:

	virtual bool UsesInstanceArgument() const override
	{
		return true;
	}

	/** Never reachable; the bake rejects it. */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"))
	int32 TakesInstance(int32 Instance);
};
