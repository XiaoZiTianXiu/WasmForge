// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "ToolsetRegistry/ToolsetDefinition.h"

#include "ManifestBakerTest.generated.h"

/** Fixture toolset used by the manifest baker spec. */
UCLASS(Blueprintable, Hidden)
class UManifestBakerTestToolset : public UToolsetDefinition
{
	GENERATED_BODY()

public:
	/** Documented tool with a typed parameter. */
	UFUNCTION(meta = (AICallable), Category = Fake)
	static FString DocumentedTool(const FString& InText)
	{
		return InText;
	}

	/** Tool taking a default-valued parameter. */
	UFUNCTION(meta = (AICallable), Category = Fake)
	static int32 ToolWithDefault(int32 Value = 42)
	{
		return Value;
	}

	/** Tool with a custom-named WorldContext parameter. */
	UFUNCTION(meta = (AICallable, WorldContext = "WorldRef"), Category = Fake)
	static int32 ToolWithWorldContext(UObject* WorldRef, int32 Value)
	{
		return Value;
	}

	/** Tool with a reference param that explicitly defaults to null. */
	UFUNCTION(meta = (AICallable), Category = Fake)
	static FString ToolWithNullableRef(UObject* MaybeNull = nullptr)
	{
		return MaybeNull ? MaybeNull->GetName() : FString();
	}

	/** Tool tagged AIRuntimeCallable; must be registered in cooked builds too. */
	UFUNCTION(meta = (AIRuntimeCallable), Category = Fake)
	static FString RuntimeTool(const FString& InText)
	{
		return InText;
	}

	/** Tool that declares read-only access. */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = Fake)
	static FString ReadTool(const FString& InText)
	{
		return InText;
	}

	/** Tool that declares write access. */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Write"), Category = Fake)
	static FString WriteTool(const FString& InText)
	{
		return InText;
	}

	UFUNCTION(meta = (AIIgnore))
	static void NotATool() {}
};

/** Fixture toolset whose one tool declares an unrecognized access mode. Kept separate from
 *  UManifestBakerTestToolset so the fallback warning is isolated to the spec that expects it. */
UCLASS(Blueprintable, Hidden)
class UBogusAccessModeToolset : public UToolsetDefinition
{
	GENERATED_BODY()

public:
	/** Declares a bogus access mode; baking should warn and fall back to Execute. */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Bogus"), Category = Fake)
	static FString BogusModeTool(const FString& InText)
	{
		return InText;
	}
};

/** Fixture toolset whose functions carry no AICallable or AIRuntimeCallable marker. */
UCLASS(Blueprintable, Hidden)
class UUnmarkedFunctionsToolset : public UToolsetDefinition
{
	GENERATED_BODY()

public:
	UFUNCTION(Category = Fake)
	static FString UnmarkedStaticFunction(const FString& InText)
	{
		return InText;
	}

	UFUNCTION(Category = Fake)
	FString UnmarkedInstanceFunction(const FString& InText) const
	{
		return InText;
	}
};
