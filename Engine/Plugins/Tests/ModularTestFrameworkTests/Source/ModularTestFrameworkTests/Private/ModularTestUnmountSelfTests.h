// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "ModularSpec.h"
#include "ModularTest.h"
#include "ModularTestUnmountSelfTests.generated.h"

// Pins the registered-parent record and unmount-plan contracts at the pure computation layer.
UCLASS()
class USelfTest_UnmountPlanContract_Spec : public UModularSpec
{
	GENERATED_BODY()
public:
	void Define() override;
};

// Drives the fixture plugin through mount -> unmount -> deferred purge -> remount at the plugin-manager layer.
// The fixture is never part of the running union, so discovery state stays untouched.
UCLASS()
class USelfTest_PluginUnmountCycle : public UModularTest
{
	GENERATED_BODY()
public:
	virtual bool ShouldSkip_Implementation(FString& OutReason) const override;
	virtual void RunTest_Implementation(UModularTestSuite* Suite) override;
	virtual bool IsTestComplete_Implementation() override;
	virtual void Teardown_Implementation(UModularTestSuite* Suite) override;

private:
	bool RemountAndFinish();

	FString ProbePackagePath;
	bool bAwaitingPurge = false;
	bool bCycleComplete = false;
};
