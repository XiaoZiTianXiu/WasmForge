// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "Dom/JsonObject.h"
#include "Kismet/KismetSystemLibrary.h"

#include "Tests/ToolsetRegistryEditorTestPermissionProvider.h"
#include "ToolsetRegistry/ToolsetDefinition.h"

#include "FunctionLibraryToolsetTest.generated.h"

/** Fake Toolset that does nothing. */
UCLASS(Blueprintable, Hidden)
class UFakeToolset : public UToolsetDefinition
{
	GENERATED_BODY()

public:

	/** Simple tool that does nothing. */
	UFUNCTION(meta = (AICallable), Category=Fake)
	static FString SimpleTool(const FString& InString)
	{
		return InString;
	}

	/** Simple tool that does nothing and returns nothing. */
	UFUNCTION(meta = (AICallable), Category=Fake)
	static void SimpleNoReturnTool(const FString& InString)
	{
		return;
	}

	/** UFunction marked as AIIgnore, should not be marked as tool. */
	UFUNCTION(meta = (AIIgnore))
	static void SimpleInternalMethod() { }
};

static TSharedPtr<FJsonObject> GetFakeToolsetExpectedSchema();

/** Fake Toolset that has method with default parameters. */
UCLASS(Blueprintable, Hidden)
class UFakeToolsetWithDefaultParams : public UToolsetDefinition
{
	GENERATED_BODY()

public:

	/** Method with some params with default values. */
	UFUNCTION(meta = (AICallable), Category=Fake)
	static FString ToolWithDefaults(const FString& InString, int InValue=42)
	{
		return FString::Printf(TEXT("%s: %d"), *InString, InValue);
	}
};

static TSharedPtr<FJsonObject> GetFakeToolsetWithDefaultParamsExpectedSchema();


/** Fake Toolset with no tools. */
UCLASS(Blueprintable, Hidden)
class UFakeToolsetWithNoTools : public UToolsetDefinition
{
	GENERATED_BODY()
};

/** Fake Toolset whose definition withholds one of its two tools. */
UCLASS(Blueprintable, Hidden)
class UFakeToolsetWithHiddenTools : public UToolsetDefinition
{
	GENERATED_BODY()

public:

	/** Withheld whenever a test names it in ToolsToHide. */
	UFUNCTION(meta = (AICallable), Category=Fake)
	static FString HiddenTool(const FString& InString)
	{
		return InString;
	}

	/** Sibling that must stay listed and callable while HiddenTool is withheld. */
	UFUNCTION(meta = (AICallable), Category=Fake)
	static FString VisibleTool(const FString& InString)
	{
		return InString;
	}

	// Set by tests. Static because GetToolsToHide is called on the shared class default object;
	// reset it at the start of each test so state cannot leak between them.
	static inline TArray<FName> ToolsToHide;

	virtual TArray<FName> GetToolsToHide_Implementation(const TScriptInterface<IToolsetPermissionProvider>&) const override
	{
		return ToolsToHide;
	}
};

/**
 * Fake Toolset whose withheld set depends on which provider is asking, unlike
 * UFakeToolsetWithHiddenTools above. Covers FFunctionLibraryToolset asking every registered
 * provider and unioning their answers, rather than assuming exactly one provider exists.
 */
UCLASS(Blueprintable, Hidden)
class UFakeToolsetWithProviderAwareHiddenTools : public UToolsetDefinition
{
	GENERATED_BODY()

public:

	/** Withheld for a provider granting the "HidesToolA" role. */
	UFUNCTION(meta = (AICallable), Category=Fake)
	static FString ToolA(const FString& InString)
	{
		return InString;
	}

	/** Withheld for a provider granting the "HidesToolB" role. */
	UFUNCTION(meta = (AICallable), Category=Fake)
	static FString ToolB(const FString& InString)
	{
		return InString;
	}

	/** Withheld for either provider - covers the union deduplicating an overlapping answer. */
	UFUNCTION(meta = (AICallable), Category=Fake)
	static FString SharedTool(const FString& InString)
	{
		return InString;
	}

	/** Never withheld by either provider. */
	UFUNCTION(meta = (AICallable), Category=Fake)
	static FString AlwaysVisibleTool(const FString& InString)
	{
		return InString;
	}

	virtual TArray<FName> GetToolsToHide_Implementation(const TScriptInterface<IToolsetPermissionProvider>& Provider) const override
	{
		TArray<FName> Hidden;
		const TArray<FString> Roles = Provider->GetGrantedRoles();
		if (Roles.Contains(TEXT("HidesToolA")))
		{
			Hidden.Add(GET_FUNCTION_NAME_CHECKED(UFakeToolsetWithProviderAwareHiddenTools, ToolA));
			Hidden.Add(GET_FUNCTION_NAME_CHECKED(UFakeToolsetWithProviderAwareHiddenTools, SharedTool));
		}
		if (Roles.Contains(TEXT("HidesToolB")))
		{
			Hidden.Add(GET_FUNCTION_NAME_CHECKED(UFakeToolsetWithProviderAwareHiddenTools, ToolB));
			Hidden.Add(GET_FUNCTION_NAME_CHECKED(UFakeToolsetWithProviderAwareHiddenTools, SharedTool));
		}
		return Hidden;
	}
};

/**
 * Fake Toolset that withholds itself in its entirety rather than tool by tool. Covers
 * UToolsetDefinition::IsToolsetHidden and FFunctionLibraryToolset treating its answer as every
 * tool withheld.
 */
UCLASS(Blueprintable, Hidden)
class UFakeToolsetThatHidesItself : public UToolsetDefinition
{
	GENERATED_BODY()

public:

	/** Registration is rejected for a toolset with no tools, so this one has to own something. */
	UFUNCTION(meta = (AICallable), Category=Fake)
	static FString OnlyTool(const FString& InString)
	{
		return InString;
	}

	// Set by tests. Static because IsToolsetHidden is asked of the shared class default object;
	// reset it at the start of each test so state cannot leak between them.
	static inline bool bHidden = false;

	virtual bool IsToolsetHidden_Implementation(const TScriptInterface<IToolsetPermissionProvider>&) const override
	{
		return bHidden;
	}
};

static TSharedPtr<FJsonObject> GetFakeToolsetWithNoToolsExpectedSchema();

/** Fake Toolset that has method with TArray parameters. */
UCLASS(Blueprintable, Hidden)
class UFakeToolsetWithArrayParams : public UToolsetDefinition
{
	GENERATED_BODY()

public:

	/** Method with some params with TArray values. */
	UFUNCTION(meta = (AICallable), Category=Fake)
	static TArray<float> ToolWithArrays(const TArray<int> ArrayParamOne, TArray<FString> ArrayParamTwo)
	{
		return TArray<float>();
	}
};

static TSharedPtr<FJsonObject> GetFakeToolsetWithArrayParamsExpectedSchema();

/** Fake Toolset that has method with TMap parameters. */
UCLASS(Blueprintable, Hidden)
class UFakeToolsetWithMapParams : public UToolsetDefinition
{
	GENERATED_BODY()

public:

	/** Method with some params with TMap values. */
	UFUNCTION(meta = (AICallable), Category=Fake)
	static TMap<FString, float> ToolWithMaps(const TMap<FString, int> MapParamOne, TMap<FString, FString> MapParamTwo)
	{
		return TMap<FString, float>();
	}
};

static TSharedPtr<FJsonObject> GetFakeToolsetWithMapParamsExpectedSchema();

/** Fake Toolset that has method with TSet parameters. */
UCLASS(Blueprintable, Hidden)
class UFakeToolsetWithSetParams : public UToolsetDefinition
{
	GENERATED_BODY()

public:

	/** Method with some params with TSet values. */
	UFUNCTION(meta = (AICallable), Category=Fake)
	static TSet<float> ToolWithSets(const TSet<int> SetParamOne, TSet<FString> SetParamTwo)
	{
		return TSet<float>();
	}
};

static TSharedPtr<FJsonObject> GetFakeToolsetWithSetParamsExpectedSchema();

/** Fake Toolset with invalid UFunctions. */
UCLASS(Blueprintable, Hidden)
class UFakeToolsetWithInvalidUFunctions : public UToolsetDefinition
{
	GENERATED_BODY()

	/** Untagged ufunction */
	UFUNCTION()
	static void UntaggedFunction() {}

	/** Non-static function */
	UFUNCTION(meta = (AICallable))
	void NonStaticFunction() const {}

	/** AICallable UFunction private method, should be marked as tool. */
	UFUNCTION(meta = (AICallable))
	static void SimplePrivateTool() {}
};


/** Fake Toolset that has error-prone method. */
UCLASS(Blueprintable, Hidden)
class UFakeErrorProneToolset : public UToolsetDefinition
{
	GENERATED_BODY()

public:

	static inline FString ErrorMessage = TEXT("Bug in this tool");

	/** Method that raises errors. */
	UFUNCTION(meta = (AICallable), Category=Fake)
	static void BuggyTool()
	{
		UKismetSystemLibrary::RaiseScriptError(ErrorMessage);
	}
};

/** Fake Toolset that with methods taking object and class params. */
UCLASS(Blueprintable, Hidden)
class UFakeToolsetWithObjectParams : public UToolsetDefinition
{
	GENERATED_BODY()

public:

	UFUNCTION(meta = (AICallable), Category = Fake)
	static void TestObjectParam(UObject* TestObject) {}

	UFUNCTION(meta = (AICallable), Category = Fake)
	static void TestClassParam(UClass* TestClass) {}
};

/** Fake Toolset with non-default version. */
UCLASS(Blueprintable, Hidden)
class UFakeToolsetWithVersionOverride : public UToolsetDefinition
{
	GENERATED_BODY()

public:
	/** AICallable  method, should be marked as tool. */
	UFUNCTION(meta = (AICallable))
	static void SimpleTool() {}

	virtual FString GetToolsetVersion() const override
	{
		return FString(TEXT("1.5"));
	}
};
