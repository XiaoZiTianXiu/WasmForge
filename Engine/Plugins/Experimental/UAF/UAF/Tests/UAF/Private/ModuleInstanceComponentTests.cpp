// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreMinimal.h"
#include "TestHarness.h"

#include "ModuleInstanceComponentTestStructs.h"
#include "Module/AnimNextModule.h"
#include "Module/AnimNextModuleInitMethod.h"
#include "Module/AnimNextModuleInstance.h"
#include "UAFAssetInstance.h"

#include <catch2/catch_test_macros.hpp>

// Regression coverage for UE-380916.
//
// FAnimNextModuleInstance and FAnimNextGraphInstance are siblings under FUAFAssetInstance. Neither derives
// from the other, so a module component must verify the owner's type before it treats the owner as a module.
// The accessors used an unchecked static_cast. A module component that reached an animation graph asset
// therefore resolved a garbage module instance, and the bind wrote through a delegate at a near-null address.
//
// The graph-instance case lives in UAFAnimGraph, which this test module does not depend on. A plain
// FUAFAssetInstance stands in for it: like a graph instance, it carries a valid ScriptStruct that is not a
// module instance.

TEST_CASE("FUAFModuleInstanceComponent.UnboundComponentResolvesNoModule", "[UAF][unit][MustPass]")
{
	// A default component on an asset has no owning instance yet
	FUAFTestModuleInstanceComponent Component;

	CHECK(Component.GetModuleInstancePtr() == nullptr);
}

TEST_CASE("FUAFModuleInstanceComponent.NonModuleOwnerResolvesNoModule", "[UAF][unit][MustPass]")
{
	TSharedPtr<FUAFAssetInstance> NonModuleInstance = MakeShared<FUAFAssetInstance>(FUAFAssetInstance::StaticStruct());
	REQUIRE(NonModuleInstance->GetScriptStruct() == FUAFAssetInstance::StaticStruct());

	FUAFTestModuleInstanceComponent& Component = NonModuleInstance->GetOrAddComponent<FUAFTestModuleInstanceComponent>();

	CHECK(Component.bBindWasCalled);
	CHECK(Component.ResolvedModuleInstance == nullptr);
	CHECK(Component.GetModuleInstancePtr() == nullptr);
}

TEST_CASE("FUAFModuleInstanceComponent.ModuleOwnerResolvesTheModule", "[UAF][unit][MustPass]")
{
	UUAFSystem* SystemAsset = NewObject<UUAFSystem>(GetTransientPackage());
	REQUIRE(SystemAsset != nullptr);

	// Skip Initialize(): a component-binding test does not need a running module
	TSharedPtr<FAnimNextModuleInstance> ModuleInstance = MakeShared<FAnimNextModuleInstance>(SystemAsset, nullptr, EAnimNextModuleInitMethod::None);
	REQUIRE(ModuleInstance.IsValid());

	FUAFTestModuleInstanceComponent& Component = ModuleInstance->GetOrAddComponent<FUAFTestModuleInstanceComponent>();

	CHECK(Component.bBindWasCalled);
	CHECK(Component.ResolvedModuleInstance == ModuleInstance.Get());
	CHECK(Component.GetModuleInstancePtr() == ModuleInstance.Get());
}
