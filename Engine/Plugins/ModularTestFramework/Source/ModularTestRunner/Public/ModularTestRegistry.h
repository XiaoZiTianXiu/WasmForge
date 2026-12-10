// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Templates/SubclassOf.h"
#include "UObject/StrongObjectPtr.h"

#if WITH_MODULAR_TEST_RUNNER

class UModularTest;

struct FRegisteredTestClass
{
	FString TestCompanion;
	TStrongObjectPtr<UClass> TestClass;
};

struct FModularTestRegistration
{
	FString PluginName;
	TArray<FRegisteredTestClass> TestClasses;
};

// Some tools (p4 sync, git checkout, archive extract) overwrite a file but preserve mtime,
// so the content hash is the only signal that catches a content swap when mtime+size look unchanged.
struct FPythonFileFingerprint
{
	FDateTime ModifiedTime;
	int64 Size = 0;
	uint64 ContentHash = 0;

	bool operator==(const FPythonFileFingerprint& Other) const
	{
		return ModifiedTime == Other.ModifiedTime && Size == Other.Size && ContentHash == Other.ContentHash;
	}

	bool operator!=(const FPythonFileFingerprint& Other) const
	{
		return !(*this == Other);
	}
};

class FModularTestRegistry
{
public:
	MODULARTESTRUNNER_API static FModularTestRegistry& Get();

	MODULARTESTRUNNER_API void AddDiscoveredTest(const FString& PluginName, const FString& TestCompanion, TSubclassOf<UModularTest> TestClass);
	MODULARTESTRUNNER_API const TMap<FString, FModularTestRegistration>& GetAllRegistrations() const;
	MODULARTESTRUNNER_API const FModularTestRegistration* FindRegistration(const FString& PluginName) const;
	MODULARTESTRUNNER_API void Clear();
	MODULARTESTRUNNER_API void RemoveCompanion(const FString& TestCompanionName);
	MODULARTESTRUNNER_API void RecordDiscoveryError(const FString& TestCompanionName, const FString& Source, const FString& Message);
	MODULARTESTRUNNER_API const TMap<FString, TMap<FString, FString>>& GetDiscoveryErrors() const;

	MODULARTESTRUNNER_API bool HasPythonFileChanged(const FString& PyFile, const FPythonFileFingerprint& Current) const;
	MODULARTESTRUNNER_API void RecordPythonFile(const FString& PyFile, const FPythonFileFingerprint& Current);
	MODULARTESTRUNNER_API void ForgetPythonFile(const FString& PyFile);
	MODULARTESTRUNNER_API void GetTrackedPythonFiles(TArray<FString>& OutFiles) const;

	const TMap<FString, TSet<FString>>& GetPluginDependencies() const { return PluginDependencies; }
	TMap<FString, TSet<FString>>& GetMutablePluginDependencies() { return PluginDependencies; }

	const TMap<FString, TSet<FString>>& GetCompanionDependencies() const { return CompanionDependencies; }
	TMap<FString, TSet<FString>>& GetMutableCompanionDependencies() { return CompanionDependencies; }

private:
	void RemoveCompanionRegistrations(const FString& TestCompanionName);

	TMap<FString, FModularTestRegistration> Registrations;
	TMap<FString, TSet<FString>> PluginDependencies;
	TMap<FString, TSet<FString>> CompanionDependencies;
	TMap<FString, FPythonFileFingerprint> PythonFileFingerprints;
	TMap<FString, TMap<FString, FString>> DiscoveryErrors;
};

#endif // WITH_MODULAR_TEST_RUNNER
