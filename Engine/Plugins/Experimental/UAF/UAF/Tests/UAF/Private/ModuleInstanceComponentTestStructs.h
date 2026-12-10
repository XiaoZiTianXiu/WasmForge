// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Module/UAFModuleInstanceComponent.h"

#include "ModuleInstanceComponentTestStructs.generated.h"

/**
 * Test-only module instance component.
 *
 * Records what the module accessor resolved to while binding. A test can then assert on the result without
 * dereferencing the pointer, so a wrong answer fails an assertion instead of crashing the runner.
 */
USTRUCT()
struct FUAFTestModuleInstanceComponent : public FUAFModuleInstanceComponent
{
	GENERATED_BODY()
	DECLARE_UAF_ASSET_INSTANCE_COMPONENT()

	// What GetModuleInstancePtr() returned during the bind. Stays null when the owner is not a module instance.
	FAnimNextModuleInstance* ResolvedModuleInstance = nullptr;

	// Separates "the bind ran and resolved nothing" from "the bind never ran"
	bool bBindWasCalled = false;

private:
	// FUAFAssetInstanceComponent interface
	virtual void OnBindToInstance() override
	{
		bBindWasCalled = true;
		ResolvedModuleInstance = GetModuleInstancePtr();
	}
};
