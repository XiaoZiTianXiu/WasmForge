// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "MTFTestContext.h"
#include "TestItemDetails.generated.h"

USTRUCT(BlueprintType, MinimalAPI)
struct FPluginDetails
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, Category = "Plugin")
	FString PluginName;

	UPROPERTY(VisibleAnywhere, Category = "Plugin", meta = (ToolTip = "Identifier this plugin is mounted by - a plugin name or Verse path, as passed to -ModularTest.Run"))
	FString MountRef;

	UPROPERTY(VisibleAnywhere, Category = "Plugin")
	FString MountState;

	UPROPERTY(VisibleAnywhere, Category = "Plugin", meta = (ToolTip = "What a mount can achieve in this process, computed before any attempt"))
	FString Loadability;

	UPROPERTY(VisibleAnywhere, Category = "Plugin")
	FString LoadabilityReason;

	UPROPERTY(VisibleAnywhere, Category = "Plugin")
	TArray<FString> CompanionEntries;

	UPROPERTY(VisibleAnywhere, Category = "Test Config", meta = (ToolTip = "One line per TestConfig entry (companion, suite allow-list, tag filter, dependency chain); empty when this plugin has no discoverable TestConfig"))
	TArray<FString> TestConfigEntries;
};

USTRUCT(BlueprintType, MinimalAPI)
struct FSuiteDetails
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, Category = "Suite")
	FString PluginName;

	UPROPERTY(VisibleAnywhere, Category = "Suite")
	FString SuiteName;
};

USTRUCT(BlueprintType, MinimalAPI)
struct FTestCaseDetails
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, Category = "Test Case")
	FString PluginName;

	UPROPERTY(VisibleAnywhere, Category = "Test Case")
	FString SuiteName;

	UPROPERTY(VisibleAnywhere, Category = "Test Case")
	FString TestName;
	
	UPROPERTY(VisibleAnywhere, Category = "Test Case")
	EMTFTestContext Context = EMTFTestContext::None;

	UPROPERTY(VisibleAnywhere, Category = "Test Case", meta = (Collapsed = false))
	FString Tags;
};

UCLASS(MinimalAPI)
class UPluginDetailsObject : public UObject
{
	GENERATED_BODY()

public:
	UPROPERTY(VisibleAnywhere, Category = "Details", meta = (ShowOnlyInnerProperties))
	FPluginDetails Details;
};

UCLASS(MinimalAPI)
class USuiteDetailsObject : public UObject
{
	GENERATED_BODY()

public:
	UPROPERTY(VisibleAnywhere, Category = "Details", meta = (ShowOnlyInnerProperties))
	FSuiteDetails Details;
};

UCLASS(MinimalAPI)
class UTestCaseDetailsObject : public UObject
{
	GENERATED_BODY()

public:
	UPROPERTY(VisibleAnywhere, Category = "Details", meta = (ShowOnlyInnerProperties))
	FTestCaseDetails Details;
};