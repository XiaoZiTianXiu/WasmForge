// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreMinimal.h"
#include "TestHarness.h"

#include "AnimNextRigVMAsset.h"
#include "Module/AnimNextModule.h"
#include "Module/AnimNextModuleInitMethod.h"
#include "Module/AnimNextModuleInstance.h"
#include "ModuleInstanceComponentTestStructs.h"
#include "Param/ParamType.h"
#include "UAFAssetInstance.h"
#include "Variables/AnimNextSharedVariables.h"
#include "Variables/AnimNextVariableReference.h"
#include "Variables/UAFInputVariableContext.h"
#include "Variables/UAFVariableScope.h"
#include "VariableOverridesCollection.h"

#include <catch2/catch_test_macros.hpp>

namespace UE::UAF::Tests
{

// Friend of UUAFRigVMAsset and the container types: authors compiled variable data by
// hand, standing in for the editor compiler
struct FInternalVariableRegistryTestFixture
{
	static UUAFSharedVariables* CreateAssetWithScopedVariables()
	{
		UUAFSharedVariables* Asset = NewObject<UUAFSharedVariables>(GetTransientPackage());

		Asset->VariableDefaults.AddProperties(
			{
				FPropertyBagPropertyDesc(TEXT("InternalVar"), EPropertyBagPropertyType::Float),
				FPropertyBagPropertyDesc(TEXT("LocalVar"), EPropertyBagPropertyType::Float)
			});
		Asset->VariableDefaults.SetValueFloat(TEXT("InternalVar"), 1.0f);
		Asset->VariableDefaults.SetValueFloat(TEXT("LocalVar"), 2.0f);
		Asset->VariableScopes.Add(TEXT("InternalVar"), EUAFVariableScope::Internal);
		Asset->VariableScopes.Add(TEXT("LocalVar"), EUAFVariableScope::Local);

		return Asset;
	}

	static UUAFSharedVariables* CreateInputProviderAsset()
	{
		UUAFSharedVariables* Asset = NewObject<UUAFSharedVariables>(GetTransientPackage());
		Asset->InputVariableDefaults.AddProperties({ FPropertyBagPropertyDesc(TEXT("InputVar"), EPropertyBagPropertyType::Float) });
		Asset->InputVariableDefaults.SetValueFloat(TEXT("InputVar"), 4.0f);
		Asset->VariableScopes.Add(TEXT("InputVar"), EUAFVariableScope::Input);
		return Asset;
	}

	static UUAFSharedVariables* CreateEmptyAsset()
	{
		return NewObject<UUAFSharedVariables>(GetTransientPackage());
	}

	// Stands in for an asset compiled before scope data existed: variables carry the
	// legacy access flags in VariableDefaults but VariableScopes is empty.
	static UUAFSharedVariables* CreateLegacyAssetWithCompiledFlags()
	{
		UUAFSharedVariables* Asset = NewObject<UUAFSharedVariables>(GetTransientPackage());

		FPropertyBagPropertyDesc PublicDesc(TEXT("LegacyPublicVar"), EPropertyBagContainerType::None, EPropertyBagPropertyType::Float);
		PublicDesc.PropertyFlags |= (uint64)CPF_NativeAccessSpecifierPublic;

		FPropertyBagPropertyDesc PrivateDesc(TEXT("LegacyPrivateVar"), EPropertyBagContainerType::None, EPropertyBagPropertyType::Float);
		PrivateDesc.PropertyFlags &= ~(uint64)CPF_NativeAccessSpecifierPublic;

		Asset->VariableDefaults.AddProperties({ PublicDesc, PrivateDesc });
		return Asset;
	}

	static void SynthesizeScopes(UUAFRigVMAsset& InAsset)
	{
		InAsset.InitializeVariableScopesFromLegacyData();
	}

	static bool HasScopes(const UUAFRigVMAsset& InAsset)
	{
		return !InAsset.VariableScopes.IsEmpty();
	}

	static void OverrideScope(UUAFRigVMAsset& InAsset, FName InName, EUAFVariableScope InScope)
	{
		InAsset.VariableScopes.FindOrAdd(InName) = InScope;
	}

	static void AddTestModuleComponent(UUAFRigVMAsset& InAsset)
	{
		InAsset.Components.Add(TInstancedStruct<FUAFAssetInstanceComponent>::Make<FUAFTestModuleInstanceComponent>());
	}
};

// Friend of FUAFAssetInstance, FUAFInstanceVariableData and FAnimNextModuleInstance:
// wires headless instance hierarchies
struct FUAFBindingTestFixture
{
	static void InitInstance(FUAFAssetInstance& InInstance, const UUAFRigVMAsset* InAsset, FUAFAssetInstance* InHost, const TSharedPtr<const FVariableOverridesCollection>& InOverrides = nullptr)
	{
		InInstance.Asset = InAsset;
		InInstance.HostInstance = InHost;
		InInstance.Variables.Initialize(InInstance, InOverrides);
	}

	static void InstallInputContext(FAnimNextModuleInstance& InModule, const TSharedRef<FUAFInputVariableContext>& InContext)
	{
		InModule.InputVariableContext = InContext;
	}

	static void AddReferencedSource(FUAFAssetInstance& InInstance, const UObject* InSource)
	{
		InInstance.Variables.AddVariablesContainer(InSource, InInstance, nullptr);
	}
};

namespace
{

EPropertyBagResult GetFloatVar(const FUAFAssetInstance& InInstance, const FAnimNextVariableReference& InRef, float& OutValue)
{
	return InInstance.GetVariable(InRef, OutValue);
}

} // namespace

TEST_CASE("ResolutionChain::AncestorInternalVisibleLocalInvisible", "[UAF][unit][MustPass]")
{
	UUAFSharedVariables* AssetA = FInternalVariableRegistryTestFixture::CreateAssetWithScopedVariables();
	UUAFSharedVariables* AssetB = FInternalVariableRegistryTestFixture::CreateEmptyAsset();

	TSharedPtr<FUAFAssetInstance> Parent = MakeShared<FUAFAssetInstance>();
	FUAFBindingTestFixture::InitInstance(*Parent, AssetA, nullptr);

	TSharedPtr<FUAFAssetInstance> Child = MakeShared<FUAFAssetInstance>();
	FUAFBindingTestFixture::InitInstance(*Child, AssetB, Parent.Get());

	const FAnimNextVariableReference InternalRef = FAnimNextVariableReference::FromName(TEXT("InternalVar"), AssetA);
	const FAnimNextVariableReference LocalRef = FAnimNextVariableReference::FromName(TEXT("LocalVar"), AssetA);

	float Value = 0.0f;

	// The parent reads both of its own variables, Local included
	CHECK(GetFloatVar(*Parent, InternalRef, Value) == EPropertyBagResult::Success);
	CHECK(Value == 1.0f);
	CHECK(GetFloatVar(*Parent, LocalRef, Value) == EPropertyBagResult::Success);
	CHECK(Value == 2.0f);

	// The child resolves the ancestor's Internal variable without referencing AssetA
	CHECK(GetFloatVar(*Child, InternalRef, Value) == EPropertyBagResult::Success);
	CHECK(Value == 1.0f);

	// Writes through the child land in the ancestor's storage
	CHECK(Child->SetVariable(InternalRef, 7.0f) == EPropertyBagResult::Success);
	CHECK(GetFloatVar(*Parent, InternalRef, Value) == EPropertyBagResult::Success);
	CHECK(Value == 7.0f);

	// The ancestor's Local variable stays invisible to the child
	CHECK(GetFloatVar(*Child, LocalRef, Value) == EPropertyBagResult::PropertyNotFound);
}

TEST_CASE("ResolutionChain::ModuleRegistryResolvesUnreferencedSources", "[UAF][unit][MustPass]")
{
	UUAFSystem* SystemAsset = NewObject<UUAFSystem>(GetTransientPackage());
	UUAFSharedVariables* SharedAsset = FInternalVariableRegistryTestFixture::CreateAssetWithScopedVariables();
	UUAFSharedVariables* EmptyAssetA = FInternalVariableRegistryTestFixture::CreateEmptyAsset();
	UUAFSharedVariables* EmptyAssetB = FInternalVariableRegistryTestFixture::CreateEmptyAsset();

	TSharedPtr<FAnimNextModuleInstance> Module = MakeShared<FAnimNextModuleInstance>(SystemAsset, nullptr, EAnimNextModuleInitMethod::None);

	// Sibling A references SharedAsset (creating the registry container); sibling B does not
	TSharedPtr<FUAFAssetInstance> SiblingA = MakeShared<FUAFAssetInstance>();
	FUAFBindingTestFixture::InitInstance(*SiblingA, EmptyAssetA, Module.Get());
	FUAFBindingTestFixture::AddReferencedSource(*SiblingA, SharedAsset);

	TSharedPtr<FUAFAssetInstance> SiblingB = MakeShared<FUAFAssetInstance>();
	FUAFBindingTestFixture::InitInstance(*SiblingB, EmptyAssetB, Module.Get());

	const FAnimNextVariableReference InternalRef = FAnimNextVariableReference::FromName(TEXT("InternalVar"), SharedAsset);
	const FAnimNextVariableReference LocalRef = FAnimNextVariableReference::FromName(TEXT("LocalVar"), SharedAsset);

	// Sibling A writes through its referenced container; sibling B reads the same value
	// through the module registry despite never referencing the source
	CHECK(SiblingA->SetVariable(InternalRef, 9.0f) == EPropertyBagResult::Success);

	float Value = 0.0f;
	CHECK(GetFloatVar(*SiblingB, InternalRef, Value) == EPropertyBagResult::Success);
	CHECK(Value == 9.0f);

	// Local variables stay invisible through the registry too
	CHECK(GetFloatVar(*SiblingB, LocalRef, Value) == EPropertyBagResult::PropertyNotFound);
}

// Mirrors two Anim Tree / State Tree nodes instancing the same asset: variables declared on
// the asset itself are per instance, and each instance's subtree resolves its own copy
TEST_CASE("ResolutionChain::AssetInstanceOwnVariablesArePerInstance", "[UAF][unit][MustPass]")
{
	UUAFSystem* SystemAsset = NewObject<UUAFSystem>(GetTransientPackage());
	UUAFSharedVariables* TreeAsset = FInternalVariableRegistryTestFixture::CreateAssetWithScopedVariables();
	UUAFSharedVariables* ChildAsset = FInternalVariableRegistryTestFixture::CreateEmptyAsset();
	UUAFSharedVariables* OtherAsset = FInternalVariableRegistryTestFixture::CreateEmptyAsset();

	TSharedPtr<FAnimNextModuleInstance> Module = MakeShared<FAnimNextModuleInstance>(SystemAsset, nullptr, EAnimNextModuleInitMethod::None);

	TSharedPtr<FUAFAssetInstance> InstanceA = MakeShared<FUAFAssetInstance>(TreeAsset, Module.Get());
	TSharedPtr<FUAFAssetInstance> InstanceB = MakeShared<FUAFAssetInstance>(TreeAsset, Module.Get());

	const FAnimNextVariableReference InternalRef = FAnimNextVariableReference::FromName(TEXT("InternalVar"), TreeAsset);
	const FAnimNextVariableReference LocalRef = FAnimNextVariableReference::FromName(TEXT("LocalVar"), TreeAsset);

	// Writes to one instance do not affect the other
	CHECK(InstanceA->SetVariable(InternalRef, 5.0f) == EPropertyBagResult::Success);
	CHECK(InstanceA->SetVariable(LocalRef, 6.0f) == EPropertyBagResult::Success);

	float Value = 0.0f;
	CHECK(GetFloatVar(*InstanceA, InternalRef, Value) == EPropertyBagResult::Success);
	CHECK(Value == 5.0f);
	CHECK(GetFloatVar(*InstanceA, LocalRef, Value) == EPropertyBagResult::Success);
	CHECK(Value == 6.0f);
	CHECK(GetFloatVar(*InstanceB, InternalRef, Value) == EPropertyBagResult::Success);
	CHECK(Value == 1.0f);
	CHECK(GetFloatVar(*InstanceB, LocalRef, Value) == EPropertyBagResult::Success);
	CHECK(Value == 2.0f);

	// A child referencing the tree's asset shares its nearest instance's container
	TSharedPtr<FUAFAssetInstance> ChildOfA = MakeShared<FUAFAssetInstance>();
	FUAFBindingTestFixture::InitInstance(*ChildOfA, ChildAsset, InstanceA.Get());
	FUAFBindingTestFixture::AddReferencedSource(*ChildOfA, TreeAsset);

	CHECK(GetFloatVar(*ChildOfA, InternalRef, Value) == EPropertyBagResult::Success);
	CHECK(Value == 5.0f);
	CHECK(ChildOfA->SetVariable(InternalRef, 8.0f) == EPropertyBagResult::Success);
	CHECK(GetFloatVar(*InstanceA, InternalRef, Value) == EPropertyBagResult::Success);
	CHECK(Value == 8.0f);
	CHECK(GetFloatVar(*InstanceB, InternalRef, Value) == EPropertyBagResult::Success);
	CHECK(Value == 1.0f);

	// The instances' copies are not published to the module registry, so instances outside
	// their subtrees cannot reach them
	TSharedPtr<FUAFAssetInstance> Unrelated = MakeShared<FUAFAssetInstance>();
	FUAFBindingTestFixture::InitInstance(*Unrelated, OtherAsset, Module.Get());
	CHECK(GetFloatVar(*Unrelated, InternalRef, Value) == EPropertyBagResult::PropertyNotFound);
}

// Mirrors RunGraph: the node allocates a host instance with Override Variables, then the
// injected graph is allocated as a child with no overrides and must read the override storage
TEST_CASE("ResolutionChain::ChildSharesHostOverrideContainer", "[UAF][unit][MustPass]")
{
	UUAFSystem* SystemAsset = NewObject<UUAFSystem>(GetTransientPackage());
	UUAFSharedVariables* SharedAsset = FInternalVariableRegistryTestFixture::CreateAssetWithScopedVariables();
	UUAFSharedVariables* HostAsset = FInternalVariableRegistryTestFixture::CreateEmptyAsset();
	UUAFSharedVariables* ChildAsset = FInternalVariableRegistryTestFixture::CreateEmptyAsset();

	TSharedPtr<FAnimNextModuleInstance> Module = MakeShared<FAnimNextModuleInstance>(SystemAsset, nullptr, EAnimNextModuleInitMethod::None);

	// Stands in for the RunGraph node's pin memory
	float OverrideMemory = 42.0f;
	TSharedPtr<FVariableOverridesCollection> Overrides = MakeShared<FVariableOverridesCollection>();
	TArray<FVariableOverrides::FOverride> AssetOverrides;
	AssetOverrides.Emplace(TEXT("InternalVar"), FAnimNextParamType::GetType<float>(), reinterpret_cast<uint8*>(&OverrideMemory));
	Overrides->Collection.Emplace(static_cast<const UUAFRigVMAsset*>(SharedAsset), MoveTemp(AssetOverrides));

	TSharedPtr<FUAFAssetInstance> Host = MakeShared<FUAFAssetInstance>();
	FUAFBindingTestFixture::InitInstance(*Host, HostAsset, Module.Get(), Overrides);

	// The child references SharedAsset directly and so holds its own container for it, as an
	// injected graph does for each of its variable sources
	TSharedPtr<FUAFAssetInstance> Child = MakeShared<FUAFAssetInstance>();
	FUAFBindingTestFixture::InitInstance(*Child, ChildAsset, Host.Get());
	FUAFBindingTestFixture::AddReferencedSource(*Child, SharedAsset);

	const FAnimNextVariableReference InternalRef = FAnimNextVariableReference::FromName(TEXT("InternalVar"), SharedAsset);

	float Value = 0.0f;
	CHECK(GetFloatVar(*Host, InternalRef, Value) == EPropertyBagResult::Success);
	CHECK(Value == 42.0f);

	// The child's container must be the host's override container, not a registry container
	// holding the compiled default
	CHECK(GetFloatVar(*Child, InternalRef, Value) == EPropertyBagResult::Success);
	CHECK(Value == 42.0f);

	// Sharing is live: the host's owner rewrites the override memory every tick
	OverrideMemory = 43.0f;
	CHECK(GetFloatVar(*Child, InternalRef, Value) == EPropertyBagResult::Success);
	CHECK(Value == 43.0f);
}

// A source that only an instance's Override Variables name still adds its module components to the module
TEST_CASE("ResolutionChain::OverrideOnlySourceAddsModuleComponents", "[UAF][unit][MustPass]")
{
	UUAFSystem* SystemAsset = NewObject<UUAFSystem>(GetTransientPackage());
	UUAFSharedVariables* SharedAsset = FInternalVariableRegistryTestFixture::CreateAssetWithScopedVariables();
	FInternalVariableRegistryTestFixture::AddTestModuleComponent(*SharedAsset);
	UUAFSharedVariables* HostAsset = FInternalVariableRegistryTestFixture::CreateEmptyAsset();

	TSharedPtr<FAnimNextModuleInstance> Module = MakeShared<FAnimNextModuleInstance>(SystemAsset, nullptr, EAnimNextModuleInitMethod::None);

	float OverrideMemory = 42.0f;
	TSharedPtr<FVariableOverridesCollection> Overrides = MakeShared<FVariableOverridesCollection>();
	TArray<FVariableOverrides::FOverride> AssetOverrides;
	AssetOverrides.Emplace(TEXT("InternalVar"), FAnimNextParamType::GetType<float>(), reinterpret_cast<uint8*>(&OverrideMemory));
	Overrides->Collection.Emplace(static_cast<const UUAFRigVMAsset*>(SharedAsset), MoveTemp(AssetOverrides));

	CHECK(Module->TryGetComponent<FUAFTestModuleInstanceComponent>() == nullptr);

	// HostAsset doesn't reference SharedAsset, so only the override makes it live
	TSharedPtr<FUAFAssetInstance> Host = MakeShared<FUAFAssetInstance>();
	FUAFBindingTestFixture::InitInstance(*Host, HostAsset, Module.Get(), Overrides);

	CHECK(Module->TryGetComponent<FUAFTestModuleInstanceComponent>() != nullptr);
	CHECK(Host->TryGetComponent<FUAFTestModuleInstanceComponent>() == nullptr);
}

TEST_CASE("ResolutionChain::LocalPrivateToDefiningAsset", "[UAF][unit][MustPass]")
{
	UUAFSystem* SystemAsset = NewObject<UUAFSystem>(GetTransientPackage());
	UUAFSharedVariables* SharedAsset = FInternalVariableRegistryTestFixture::CreateAssetWithScopedVariables();
	UUAFSharedVariables* EmptyAsset = FInternalVariableRegistryTestFixture::CreateEmptyAsset();

	TSharedPtr<FAnimNextModuleInstance> Module = MakeShared<FAnimNextModuleInstance>(SystemAsset, nullptr, EAnimNextModuleInitMethod::None);

	// Owner instance whose OWN asset is SharedAsset -> may read its own Local
	TSharedPtr<FUAFAssetInstance> Owner = MakeShared<FUAFAssetInstance>();
	FUAFBindingTestFixture::InitInstance(*Owner, SharedAsset, Module.Get());

	// A different instance that DIRECTLY references SharedAsset (holds its container)
	TSharedPtr<FUAFAssetInstance> Referencer = MakeShared<FUAFAssetInstance>();
	FUAFBindingTestFixture::InitInstance(*Referencer, EmptyAsset, Module.Get());
	FUAFBindingTestFixture::AddReferencedSource(*Referencer, SharedAsset);

	const FAnimNextVariableReference InternalRef = FAnimNextVariableReference::FromName(TEXT("InternalVar"), SharedAsset);
	const FAnimNextVariableReference LocalRef = FAnimNextVariableReference::FromName(TEXT("LocalVar"), SharedAsset);

	float Value = 0.0f;

	// The defining asset's own instance reads its Local
	CHECK(GetFloatVar(*Owner, LocalRef, Value) == EPropertyBagResult::Success);
	CHECK(Value == 2.0f);

	// An instance that references the asset sees Internal but not Local, even though it holds
	// the asset's container.
	CHECK(GetFloatVar(*Referencer, InternalRef, Value) == EPropertyBagResult::Success);
	CHECK(Value == 1.0f);
	CHECK(GetFloatVar(*Referencer, LocalRef, Value) == EPropertyBagResult::PropertyNotFound);

	// ...and cannot write it cross-asset either
	CHECK(Referencer->SetVariable(LocalRef, 5.0f) == EPropertyBagResult::PropertyNotFound);
}

TEST_CASE("ResolutionChain::InputDomainReadOnlyFromInside", "[UAF][unit][MustPass]")
{
	UUAFSystem* SystemAsset = NewObject<UUAFSystem>(GetTransientPackage());
	UUAFSharedVariables* ProviderAsset = FInternalVariableRegistryTestFixture::CreateInputProviderAsset();
	UUAFSharedVariables* EmptyAsset = FInternalVariableRegistryTestFixture::CreateEmptyAsset();

	TSharedPtr<FAnimNextModuleInstance> Module = MakeShared<FAnimNextModuleInstance>(SystemAsset, nullptr, EAnimNextModuleInitMethod::None);
	TSharedRef<FUAFInputVariableContext> Context = FUAFInputVariableContext::Create();
	FUAFBindingTestFixture::InstallInputContext(*Module, Context);

	TSharedPtr<FUAFAssetInstance> Child = MakeShared<FUAFAssetInstance>();
	FUAFBindingTestFixture::InitInstance(*Child, EmptyAsset, Module.Get());

	const FAnimNextVariableReference InputRef = FAnimNextVariableReference::FromName(TEXT("InputVar"), ProviderAsset);

	// Reads of an Input variable on a provider the module never referenced succeed
	// with the compiled default
	float Value = 0.0f;
	CHECK(GetFloatVar(*Child, InputRef, Value) == EPropertyBagResult::Success);
	CHECK(Value == 4.0f);

	// An external write lazily creates the entry
	const float NewValue = 11.0f;
	REQUIRE(Context->SetVariable(InputRef, FAnimNextParamType::GetType<float>(), TConstArrayView<uint8>(reinterpret_cast<const uint8*>(&NewValue), sizeof(float))) == EPropertyBagResult::Success);

	// Pending writes are not visible to internal readers until the flush
	CHECK(GetFloatVar(*Child, InputRef, Value) == EPropertyBagResult::Success);
	CHECK(Value == 4.0f);

	Context->FlushDirtyInputs();
	CHECK(GetFloatVar(*Child, InputRef, Value) == EPropertyBagResult::Success);
	CHECK(Value == 11.0f);

	// UAF-internal writes to Input variables are rejected
	CHECK(Child->SetVariable(InputRef, 99.0f) == EPropertyBagResult::PropertyNotFound);
	CHECK(GetFloatVar(*Child, InputRef, Value) == EPropertyBagResult::Success);
	CHECK(Value == 11.0f);
}

TEST_CASE("ResolutionChain::LegacyScopeSynthesisFromCompiledFlags", "[UAF][unit][MustPass]")
{
	UUAFSharedVariables* Asset = FInternalVariableRegistryTestFixture::CreateLegacyAssetWithCompiledFlags();

	// Pre-migration: no scope data recorded
	CHECK_FALSE(FInternalVariableRegistryTestFixture::HasScopes(*Asset));

	FInternalVariableRegistryTestFixture::SynthesizeScopes(*Asset);

	// Public -> Internal (cross-asset visible), Private -> Local (defining asset only).
	// Input never appears: the compiled flags encode only public and private.
	CHECK(FInternalVariableRegistryTestFixture::HasScopes(*Asset));
	CHECK(Asset->GetVariableScope(TEXT("LegacyPublicVar")) == EUAFVariableScope::Internal);
	CHECK(Asset->GetVariableScope(TEXT("LegacyPrivateVar")) == EUAFVariableScope::Local);

	// Idempotent: a second call must not overwrite already-populated scope data
	FInternalVariableRegistryTestFixture::OverrideScope(*Asset, TEXT("LegacyPublicVar"), EUAFVariableScope::Local);
	FInternalVariableRegistryTestFixture::SynthesizeScopes(*Asset);
	CHECK(Asset->GetVariableScope(TEXT("LegacyPublicVar")) == EUAFVariableScope::Local);
}

} // namespace UE::UAF::Tests
