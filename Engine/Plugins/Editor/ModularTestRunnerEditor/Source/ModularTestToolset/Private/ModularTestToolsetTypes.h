// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UObject/ObjectPtr.h"
#include "ModularTestToolsetTypes.generated.h"

/**
 * Information about a single test-enabled plugin (one entry per .uplugin with a TestConfig block).
 */
USTRUCT(BlueprintType)
struct FModularTestFrameworkPluginInfo
{
	GENERATED_BODY()

	/** The plugin whose .uplugin declared TestConfig. */
	UPROPERTY(BlueprintReadOnly, Category = "ModularTestFramework")
	FString OwningPluginName;

	/** The companion plugins that hosts the actual tests. */
	UPROPERTY(BlueprintReadOnly, Category = "ModularTestFramework")
	TArray<FString> TestCompanionNames;

	/** Absolute path to the owning plugin's root directory. */
	UPROPERTY(BlueprintReadOnly, Category = "ModularTestFramework")
	FString OwningPluginBaseDir;
};

/**
 * What this host can do with a plugin, computed from descriptor facts before any mount attempt.
 *
 * Mirrors UE::MTF::EMTFLoadabilityTier, which is a namespaced enum and so unreachable by UHT.
 */
UENUM(BlueprintType)
enum class EModularTestFrameworkLoadabilityTier : uint8
{
	/** Eligible for an in-process mount, verified per-module at execute. Eligibility is not a guarantee. */
	MountNow,

	/** A required module declares a pre-Default loading phase; only boot-time enablement loads it safely. */
	RelaunchWithChunk,

	/** A required dependency only enables under a project boot. */
	NeedsProjectBoot,

	/** This host can never load it. */
	Unavailable
};

/**
 * Whether a plugin can be mounted in this host, and why not when it cannot.
 */
USTRUCT(BlueprintType)
struct FModularTestFrameworkPluginLoadability
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "ModularTestFramework")
	EModularTestFrameworkLoadabilityTier Tier = EModularTestFrameworkLoadabilityTier::MountNow;

	/**
	 * Why the tier is not MountNow, phrased to follow the plugin name. Empty for MountNow.
	 *
	 * Most refusals mean the build is wrong rather than that this host lacks a capability, so treat a
	 * non-MountNow tier as something to report rather than something to route around.
	 */
	UPROPERTY(BlueprintReadOnly, Category = "ModularTestFramework")
	FString ReasonText;

	/** The dependency the reason describes, which may differ from the plugin asked about. */
	UPROPERTY(BlueprintReadOnly, Category = "ModularTestFramework")
	FString RootPluginName;
};

/**
 * On-disk layout for authoring tests in a companion plugin.
 */
USTRUCT(BlueprintType)
struct FModularTestFrameworkPluginLayout
{
	GENERATED_BODY()

	/** True if the companion plugin was found. */
	UPROPERTY(BlueprintReadOnly, Category = "ModularTest")
	bool bFound = false;

	/** Companion plugin name. */
	UPROPERTY(BlueprintReadOnly, Category = "ModularTest")
	FString PluginName;

	/** Plugin root directory. */
	UPROPERTY(BlueprintReadOnly, Category = "ModularTest")
	FString BaseDir;

	/** Absolute path to the .uplugin descriptor. */
	UPROPERTY(BlueprintReadOnly, Category = "ModularTest")
	FString UPluginPath;

	/** <BaseDir>/Content. May not exist on disk yet. */
	UPROPERTY(BlueprintReadOnly, Category = "ModularTest")
	FString ContentDir;

	/** Where new .py test files must be placed. */
	UPROPERTY(BlueprintReadOnly, Category = "ModularTest")
	FString PythonTestsDir;

	/** Where new verse test files must be placed. */
	UPROPERTY(BlueprintReadOnly, Category = "ModularTest")
	FString VerseTestsDir;
};

/**
 * A single overridable UFUNCTION on a Modular Test Framework base class.
 */
USTRUCT(BlueprintType)
struct FModularTestFrameworkOverridableMethod
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "ModularTestFramework")
	FString Name;

	UPROPERTY(BlueprintReadOnly, Category = "ModularTestFramework")
	FString Description;

	UPROPERTY(BlueprintReadOnly, Category = "ModularTestFramework")
	FString ReturnType;
};

/**
 * Reflected API of a Modular Test Framework base class - its UClass and its overridable UFUNCTIONs.
 */
USTRUCT(BlueprintType)
struct FModularTestFrameworkClassApi
{
	GENERATED_BODY()

	/** The reflected UClass. */
	UPROPERTY(BlueprintReadOnly, Category = "ModularTestFramework")
	TObjectPtr<UClass> Class;

	/** UFUNCTIONs subclasses are meant to override (BlueprintNativeEvent). Inherited methods included. */
	UPROPERTY(BlueprintReadOnly, Category = "ModularTestFramework")
	TArray<FModularTestFrameworkOverridableMethod> OverridableMethods;
};

/**
 * What this host is doing right now, for a caller with no access to the log.
 */
USTRUCT(BlueprintType)
struct FModularTestFrameworkRunState
{
	GENERATED_BODY()

	/** False for a run started from the runner UI or a toolset, so it never means "no run". */
	UPROPERTY(BlueprintReadOnly, Category = "ModularTestFramework")
	bool bRunRequestedOnCommandLine = false;

	/** Zero also means discovery has not finished, not only that nothing matched. */
	UPROPERTY(BlueprintReadOnly, Category = "ModularTestFramework")
	int32 RegisteredEntries = 0;

	/** True through the final suite teardown. */
	UPROPERTY(BlueprintReadOnly, Category = "ModularTestFramework")
	bool bRunning = false;

	/** Dispatched, not reported: a skipped test never reports an outcome. */
	UPROPERTY(BlueprintReadOnly, Category = "ModularTestFramework")
	int32 CompletedTests = 0;

	/** Cumulative across passes, so it is not comparable to TotalTests. */
	UPROPERTY(BlueprintReadOnly, Category = "ModularTestFramework")
	int32 ReportedOutcomes = 0;

	/** The pass in flight, not the whole run. */
	UPROPERTY(BlueprintReadOnly, Category = "ModularTestFramework")
	int32 TotalTests = 0;

	UPROPERTY(BlueprintReadOnly, Category = "ModularTestFramework")
	int32 CompletedPasses = 0;

	UPROPERTY(BlueprintReadOnly, Category = "ModularTestFramework")
	FString CurrentTestPath;

	UPROPERTY(BlueprintReadOnly, Category = "ModularTestFramework")
	FString PhaseDisplayName;

	UPROPERTY(BlueprintReadOnly, Category = "ModularTestFramework")
	FString SuiteDisplayName;

	/** Zero when no phase is in flight. */
	UPROPERTY(BlueprintReadOnly, Category = "ModularTestFramework")
	double PhaseElapsedSeconds = 0.0;

	/** Zero when the phase declares no budget. */
	UPROPERTY(BlueprintReadOnly, Category = "ModularTestFramework")
	double PhaseBudgetSeconds = 0.0;

	/** Zero once the run ends; no completed duration is kept. */
	UPROPERTY(BlueprintReadOnly, Category = "ModularTestFramework")
	double RunElapsedSeconds = 0.0;

	UPROPERTY(BlueprintReadOnly, Category = "ModularTestFramework")
	FString DetailText;
};