// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS
#if WITH_EDITOR

#include "CQTest.h"

#include "Component/AnimNextComponent.h"
#include "Module/AnimNextModule.h"
#include "Module/AnimNextModuleInitMethod.h"
#include "Module/AnimNextModuleInstance.h"
#include "Module/UAFMeshTransformComponent.h"
#include "RigVMCore/RigVMWorldTransformDataSource.h"

namespace
{

const FTransform TestTransformA(
	FQuat(FVector(0.0, 0.0, 1.0), 0.5),
	FVector(10.0, 20.0, 30.0),
	FVector(1.5, 1.5, 1.5));

const FTransform TestTransformB(
	FQuat(FVector(1.0, 0.0, 0.0), 1.0),
	FVector(-5.0, 7.0, 100.0),
	FVector(2.0, 2.0, 2.0));

bool TransformsNearlyEqual(const FTransform& A, const FTransform& B)
{
	return A.Equals(B, UE_KINDA_SMALL_NUMBER);
}

} // namespace

TEST_CLASS(FUAFMeshTransformComponentTests, "Animation.UAF.Functional")
{
	UUAFSystem* Asset = nullptr;
	TUniquePtr<FAnimNextModuleInstance> ModuleInstance;

	BEFORE_EACH()
	{
		// Scaffolding only - skip Initialize() (private) since component-contract tests don't need a running module.
		Asset = NewObject<UUAFSystem>(GetTransientPackage());
		ASSERT_THAT(IsNotNull(Asset));
		ModuleInstance = MakeUnique<FAnimNextModuleInstance>(Asset, NewObject<UUAFComponent>(), EAnimNextModuleInitMethod::None);
	}

	AFTER_EACH()
	{
		ModuleInstance.Reset();
		Asset = nullptr;
	}

	TEST_METHOD(Storage_Roundtrip)
	{
		FUAFMeshTransformComponent& Component = ModuleInstance->GetOrAddComponent<FUAFMeshTransformComponent>();

		ASSERT_THAT(IsTrue(TransformsNearlyEqual(Component.GetMeshTransform(), FTransform::Identity)));

		Component.SetMeshTransform(TestTransformA);
		ASSERT_THAT(IsTrue(TransformsNearlyEqual(Component.GetMeshTransform(), TestTransformA)));

		Component.SetMeshTransform(TestTransformB);
		ASSERT_THAT(IsTrue(TransformsNearlyEqual(Component.GetMeshTransform(), TestTransformB)));
	}

	TEST_METHOD(DataSource_LazyCreate)
	{
		FUAFMeshTransformComponent& Component = ModuleInstance->GetOrAddComponent<FUAFMeshTransformComponent>();

		URigVMWorldTransformDataSource* First = Component.GetWorldTransformDataSource();
		ASSERT_THAT(IsNotNull(First));

		URigVMWorldTransformDataSource* Second = Component.GetWorldTransformDataSource();
		ASSERT_THAT(AreEqual(First, Second));
	}

	TEST_METHOD(DataSource_SeededFromCurrent)
	{
		FUAFMeshTransformComponent& Component = ModuleInstance->GetOrAddComponent<FUAFMeshTransformComponent>();

		// First GetWorldTransformDataSource() must seed from the current value, not Identity.
		Component.SetMeshTransform(TestTransformA);

		URigVMWorldTransformDataSource* DataSource = Component.GetWorldTransformDataSource();
		ASSERT_THAT(IsNotNull(DataSource));
		ASSERT_THAT(IsTrue(TransformsNearlyEqual(DataSource->GetWorldTransform(), TestTransformA)));
	}

	TEST_METHOD(DataSource_MirrorsMeshTransform)
	{
		FUAFMeshTransformComponent& Component = ModuleInstance->GetOrAddComponent<FUAFMeshTransformComponent>();

		// Data source allocated before SetMeshTransform must follow subsequent updates.
		URigVMWorldTransformDataSource* DataSource = Component.GetWorldTransformDataSource();
		ASSERT_THAT(IsNotNull(DataSource));

		Component.SetMeshTransform(TestTransformB);
		ASSERT_THAT(IsTrue(TransformsNearlyEqual(DataSource->GetWorldTransform(), TestTransformB)));
		ASSERT_THAT(IsTrue(TransformsNearlyEqual(Component.GetMeshTransform(), TestTransformB)));
	}
};

#endif // WITH_EDITOR
#endif // WITH_DEV_AUTOMATION_TESTS
