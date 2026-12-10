// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreMinimal.h"
#include "TestHarness.h"

#include "AnimNextRigVMAsset.h"
#include "Module/AnimNextModule.h"
#include "Module/AnimNextModuleInitMethod.h"
#include "Module/AnimNextModuleInstance.h"
#include "RigVMCore/RigVM.h"
#include "RigVMCore/RigVMByteCode.h"
#include "Script/UAFRigVMComponent.h"
#include "UObject/Package.h"
#include "UObject/UnrealType.h"

#include <catch2/catch_test_macros.hpp>

// Regression coverage for an out of bounds read in FUAFRigVMComponent::GetScriptEvents.
//
// URigVM serializes FunctionNamesStorage and ByteCodeStorage, and derives FunctionsStorage from them.
// URigVM::PostLoad skips that derivation in the editor and leaves it to the asset recompile in
// HandlePackageDone. The component init path does not derive it either: InitEntry calls
// URigVM::InitializeInstance, and only URigVM::Initialize resolves functions.
//
// A nested synchronous package load can therefore register a UUAFComponent and reach GetScriptEvents
// before the recompile runs. The bytecode still carries entries while the function table is empty, and
// indexing that table with a bytecode CallableIndex read past the end.

namespace UE::UAF::Tests
{

// UUAFRigVMAsset::RigVM is protected, so this fixture is declared a friend of the asset
struct FRigVMComponentScriptEventsTestFixture
{
	// Builds the VM state that a freshly loaded, not yet recompiled asset has: one serialized
	// function name, one bytecode entry that calls it, and an unresolved (empty) function table
	static URigVM* CreateUnresolvedVM()
	{
		URigVM* VM = NewObject<URigVM>(GetTransientPackage());

		// Stands in for the serialized function name list
		VM->GetFunctionNames().Add(TEXT("UAFTests_MissingFunction"));

		FRigVMByteCode& ByteCode = VM->GetByteCode();

		// Callable index 0 addresses the serialized name list, and reads past the end of the
		// empty function table
		TArray<FRigVMOperand> NoOperands;
		FRigVMOperandArray NoOperandsView(NoOperands);
		ByteCode.AddExecuteOp(0, NoOperandsView, 0, 0);
		ByteCode.AddExitOp();

		// FRigVMByteCode::Entries is private and its friend list is engine internal, so reach the
		// property by reflection rather than add a friend to a shared engine header
		const FArrayProperty* EntriesProperty = CastField<FArrayProperty>(FRigVMByteCode::StaticStruct()->FindPropertyByName(FName(TEXT("Entries"))));
		checkf(EntriesProperty != nullptr, TEXT("FRigVMByteCode::Entries was renamed or is no longer reflected."));

		FScriptArrayHelper EntriesHelper(EntriesProperty, EntriesProperty->ContainerPtrToValuePtr<void>(&ByteCode));
		FRigVMByteCodeEntry& Entry = *reinterpret_cast<FRigVMByteCodeEntry*>(EntriesHelper.GetRawPtr(EntriesHelper.AddValue()));
		Entry.Name = TEXT("UAFTestsEvent");
		Entry.InstructionIndex = 0;

		return VM;
	}

	static void SetAssetVM(UUAFRigVMAsset* InAsset, URigVM* InVM)
	{
		InAsset->RigVM = InVM;
	}
};

}

TEST_CASE("FUAFRigVMComponent.UnresolvedFunctionTableReportsNoScriptEvents", "[UAF][unit][MustPass]")
{
	using namespace UE::UAF::Tests;

	URigVM* VM = FRigVMComponentScriptEventsTestFixture::CreateUnresolvedVM();
	REQUIRE(VM != nullptr);

	// The state that the out of bounds read needs
	REQUIRE(VM->GetByteCode().NumEntries() == 1);
	REQUIRE(VM->GetFunctionNames().Num() == 1);
	REQUIRE(VM->GetFunctions().Num() == 0);

	UUAFSystem* SystemAsset = NewObject<UUAFSystem>(GetTransientPackage());
	REQUIRE(SystemAsset != nullptr);
	FRigVMComponentScriptEventsTestFixture::SetAssetVM(SystemAsset, VM);

	// Skip Initialize(): the read happens before it sets up any tick function
	TSharedPtr<FAnimNextModuleInstance> ModuleInstance = MakeShared<FAnimNextModuleInstance>(SystemAsset, nullptr, EAnimNextModuleInitMethod::None);
	REQUIRE(ModuleInstance.IsValid());

	FUAFRigVMComponent& Component = ModuleInstance->GetOrAddComponent<FUAFRigVMComponent>();

	// Binding runs InitEntry, which calls InitializeInstance. That leaves the table unresolved
	REQUIRE(VM->GetFunctions().Num() == 0);

	CHECK(Component.GetScriptEvents().Num() == 0);
}
