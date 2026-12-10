// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AnimNextTest.h"
#include "Animation/BuiltInAttributeTypes.h"
#include "UAF/AbstractSkeleton/AbstractSkeletonSetBinding.h"
#include "UAF/AbstractSkeleton/SetBindingFactory.h"
#include "UAF/Attributes/UAFAttributeSchema.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/WeakObjectPtr.h"

namespace UE::UAF::Tests
{
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUAFAttributeSchemaCacheTest, "Animation.UAF.Attributes.UAFAttributeSchemaCache", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FUAFAttributeSchemaCacheTest::RunTest(const FString& InParameters)
	{
		ON_SCOPE_EXIT{ FUtils::CleanupAfterTests(); };

		UFactory* BindingFactory = NewObject<UFactory>(GetTransientPackage(), UAbstractSkeletonSetBindingFactory::StaticClass());
		UE_RETURN_ON_ERROR(BindingFactory != nullptr, "Failed to create factory");

		// Rooted for the whole test; the binding is the only thing that keeps its schemas reachable
		TStrongObjectPtr<UAbstractSkeletonSetBinding> Binding(CastChecked<UAbstractSkeletonSetBinding>(
			BindingFactory->FactoryCreateNew(UAbstractSkeletonSetBinding::StaticClass(), GetTransientPackage(), TEXT("TestBindingAsset"), RF_Transient, nullptr, nullptr, NAME_None)));
		UE_RETURN_ON_ERROR(Binding.IsValid(), "Failed to create binding asset");

		// A binding with no skeleton has nothing to bake
		AddErrorIfFalse(Binding->GetOrAddAttributeSchema(nullptr) == nullptr, TEXT("A binding with no skeleton should not produce a schema"));

		USkeleton* Skeleton = NewObject<USkeleton>(GetTransientPackage(), USkeleton::StaticClass(), TEXT("TestSkeletonAsset"), RF_Transient);
		UE_RETURN_ON_ERROR(Skeleton != nullptr, "Failed to create skeleton asset");

		{
			FReferenceSkeleton& RefSkeleton = const_cast<FReferenceSkeleton&>(Skeleton->GetReferenceSkeleton());
			FReferenceSkeletonModifier SkeletonModifier(RefSkeleton, Skeleton);

			SkeletonModifier.Add(FMeshBoneInfo(TEXT("Root"), TEXT("Root"), INDEX_NONE), FTransform::Identity);
			SkeletonModifier.Add(FMeshBoneInfo(TEXT("Pelvis"), TEXT("Root"), 0), FTransform::Identity);
		}

		UE_RETURN_ON_ERROR(Binding->SetSkeleton(Skeleton), "Failed to set skeleton on our binding");

		// First use bakes, second use is a cache hit and must hand back the same instance
		const UUAFAttributeSchema* Schema = Binding->GetOrAddAttributeSchema(nullptr);
		UE_RETURN_ON_ERROR(Schema != nullptr, "A binding with a skeleton should produce a schema");
		AddErrorIfFalse(Binding->GetOrAddAttributeSchema(nullptr) == Schema, TEXT("Repeated gets should return the cached schema rather than rebaking"));

		// AddReferencedObjects is the only thing rooting the schema, so it has to survive a collection
		TWeakObjectPtr<const UUAFAttributeSchema> WeakSchema(Schema);

		CollectGarbage(RF_NoFlags);

		AddErrorIfFalse(WeakSchema.IsValid(), TEXT("A cached schema should survive garbage collection while its binding is reachable"));
		AddErrorIfFalse(Binding->GetOrAddAttributeSchema(nullptr) == Schema, TEXT("A cached schema should still be cached after garbage collection"));

		// Discarding the cache orphans the schema, so the next get rebakes and the old instance becomes collectable
		Binding->ResetAttributeSchemas();

		const UUAFAttributeSchema* RebakedSchema = Binding->GetOrAddAttributeSchema(nullptr);
		UE_RETURN_ON_ERROR(RebakedSchema != nullptr, "A reset binding should rebake on next use");
		AddErrorIfFalse(RebakedSchema != Schema, TEXT("Resetting should discard the cached schema rather than reuse it"));

		Binding->ResetAttributeSchemas();

		CollectGarbage(RF_NoFlags);

		AddErrorIfFalse(!WeakSchema.IsValid(), TEXT("A discarded schema should be collected once nothing reports it"));

		// Editing the bindings invalidates the cache through OnBindingsChanged
		const UUAFAttributeSchema* SchemaBeforeEdit = Binding->GetOrAddAttributeSchema(nullptr);
		UE_RETURN_ON_ERROR(SchemaBeforeEdit != nullptr, "Expected a schema before editing the bindings");

		AddErrorIfFalse(Binding->AddAttributeToSet(TEXT("TestCurve"), FFloatAnimationAttribute::StaticStruct(), FUAFSetGuid()), TEXT("Failed to add an attribute to the binding"));
		AddErrorIfFalse(Binding->GetOrAddAttributeSchema(nullptr) != SchemaBeforeEdit, TEXT("Editing the bindings should invalidate the cached schema"));

		return true;
	}
}

#endif // WITH_DEV_AUTOMATION_TESTS
