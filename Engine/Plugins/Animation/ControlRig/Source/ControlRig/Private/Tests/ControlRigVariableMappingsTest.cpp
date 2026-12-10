// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "Components/SceneComponent.h"
#include "ControlRig.h"
#include "ControlRigAssetReference.h"
#include "ControlRigRuntimeAsset.h"
#include "Rigs/RigHierarchy.h"
#include "RigVMCore/RigVM.h"
#include "RigVMCore/RigVMPropertyBag.h"
#include "RigVMTypeUtils.h"
#include "Tools/ControlRigVariableMappings.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

// These tests drive FControlRigVariableMappings the way FAnimNode_ControlRig does: InitializeProperties
// maps properties of the anim instance onto rig variables, and PropagateInputProperties copies them every
// update. A scene component stands in for the anim instance, because it has an FVector property and
// needs no compiled Animation Blueprint.
namespace UE::ControlRig::Private::VariableMappingsTests
{
	const FName OffsetName(TEXT("Offset"));
	const FName AddedName(TEXT("Added"));
	const FName SourcePropertyName(TEXT("RelativeLocation"));
	const FVector SourceValue(1.0, 2.0, 3.0);

	// Returns a reflected member that C++ access rules hide from this test
	template<typename TValue>
	TValue& GetReflectedMember(const UStruct& Struct, void* Container, const FName MemberName)
	{
		const FProperty* Property = Struct.FindPropertyByName(MemberName);
		checkf(Property != nullptr, TEXT("%s has no reflected member %s"), *Struct.GetName(), *MemberName.ToString());
		return *Property->ContainerPtrToValuePtr<TValue>(Container);
	}

	FRigVMPropertyBag& GetAssetVariables(UControlRigRuntimeAsset& Asset)
	{
		return GetReflectedMember<FRigVMPropertyBag>(*URigVMRuntimeAsset::StaticClass(), &Asset, TEXT("Variables"));
	}

	// Describes a public, writable struct variable
	FRigVMPropertyDescription MakeStructVariable(const FName Name, UScriptStruct* Struct)
	{
		return FRigVMPropertyDescription(Name, RigVMTypeUtils::GetUniqueStructTypeName(Struct), Struct, FString(), CPF_Edit | CPF_BlueprintVisible, TMap<FName, FString>());
	}

	/**
	 * FAnimBlueprintPathFixture
	 *
	 * A Control Rig asset with one FVector variable and no graph, a rig instance of it, and the mappings
	 * an Animation Blueprint would build for one exposed pin.
	 *
	 * The variable API of URigVMRuntimeAsset is protected, so the fixture fills the Variables bag through
	 * reflection. Instancing a rig needs the VM, and copies the hierarchy into the instance.
	 */
	struct FAnimBlueprintPathFixture
	{
		FAnimBlueprintPathFixture()
		{
			Asset.Reset(NewObject<UControlRigRuntimeAsset>(GetTransientPackage(), NAME_None, RF_Transient));
			GetReflectedMember<TObjectPtr<URigVM>>(*URigVMRuntimeAsset::StaticClass(), Asset.Get(), TEXT("VM")) = NewObject<URigVM>(Asset.Get());
			Asset->SetHierarchy(NewObject<URigHierarchy>(Asset.Get()));
			GetAssetVariables(*Asset).AddProperties({ MakeStructVariable(OffsetName, TBaseStructure<FVector>::Get()) });

			Reference = FControlRigAssetStrongReference(TObjectPtr<UControlRigRuntimeAsset>(Asset.Get()));
			ControlRig.Reset(Reference.CreateInstance(GetTransientPackage()));

			Source.Reset(NewObject<USceneComponent>(GetTransientPackage(), NAME_None, RF_Transient));
			Source->SetRelativeLocation_Direct(SourceValue);

			SourcePropertyNames.Add(SourcePropertyName);
			DestPropertyNames.Add(OffsetName);

			if (ControlRig.IsValid())
			{
				Mappings.InitializeProperties(USceneComponent::StaticClass(), ControlRig.Get(), Reference, SourcePropertyNames, DestPropertyNames);
			}
		}

		void Propagate()
		{
			Mappings.PropagateInputProperties(Source.Get(), ControlRig.Get(), DestPropertyNames);
		}

		const FRigVMExternalVariable GetOffsetVariable() const
		{
			return ControlRig->GetPublicVariableByName(OffsetName);
		}

		TStrongObjectPtr<UControlRigRuntimeAsset> Asset;
		FControlRigAssetStrongReference Reference;
		TStrongObjectPtr<UControlRig> ControlRig;
		TStrongObjectPtr<USceneComponent> Source;
		TArray<FName> SourcePropertyNames;
		TArray<FName> DestPropertyNames;
		FControlRigVariableMappings Mappings;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigVariableMappingsFollowsARigCompile, "Animation.ControlRig.VariableMappings.AnimBlueprintPath.FollowsARigCompile", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

// A compile that adds a variable to a rig asset replaces the variable storage of every rig instance in
// place, without reinstancing, and frees the old storage. The cached copy functions point into that
// storage, so the next propagation must write into the new storage. It wrote into the freed storage
// instead, as in UE-400792 for the UAF Control Rig node.
bool FControlRigVariableMappingsFollowsARigCompile::RunTest(const FString& Parameters)
{
	using namespace UE::ControlRig::Private::VariableMappingsTests;

	FAnimBlueprintPathFixture Fixture;
	if (!TestTrue(TEXT("The rig instance was created"), Fixture.ControlRig.IsValid()))
	{
		return false;
	}

	// Without cached functions this would test the uncached path, which looks the variable up every time
	if (!TestTrue(TEXT("The mappings use cached copy functions"), Fixture.Mappings.RequiresInitAfterConstruction()))
	{
		return false;
	}

	Fixture.Propagate();
	TestEqual(TEXT("The first propagation writes the source value"), *reinterpret_cast<const FVector*>(Fixture.GetOffsetVariable().GetMemory()), SourceValue);

	// Do what a compile through the rig editor does to the asset and to its instances
	GetAssetVariables(*Fixture.Asset).AddProperties({ MakeStructVariable(AddedName, TBaseStructure<FVector>::Get()) });
	Fixture.ControlRig->CopyExternalVariableDefaultValuesFromCDO();

	Fixture.Propagate();

	const FRigVMExternalVariable OffsetVariable = Fixture.GetOffsetVariable();
	if (TestTrue(TEXT("The compiled rig still has the variable"), OffsetVariable.IsValid() && OffsetVariable.GetMemory() != nullptr))
	{
		TestEqual(TEXT("The propagation writes the source value into the new storage"), *reinterpret_cast<const FVector*>(OffsetVariable.GetMemory()), SourceValue);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControlRigVariableMappingsSkipsARetypedStruct, "Animation.ControlRig.VariableMappings.AnimBlueprintPath.SkipsARetypedStruct", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

// A compile can change the type of a mapped variable before the Animation Blueprint is recompiled. The
// source property then has the old type, and copying it into the new, smaller variable writes past the
// variable. The propagation must leave that variable alone.
bool FControlRigVariableMappingsSkipsARetypedStruct::RunTest(const FString& Parameters)
{
	using namespace UE::ControlRig::Private::VariableMappingsTests;

	FAnimBlueprintPathFixture Fixture;
	if (!TestTrue(TEXT("The rig instance was created"), Fixture.ControlRig.IsValid()))
	{
		return false;
	}

	Fixture.Propagate();

	// Compile the asset with the variable changed to a smaller struct
	FRigVMPropertyBag& AssetVariables = GetAssetVariables(*Fixture.Asset);
	AssetVariables.RemovePropertyByName(OffsetName);
	AssetVariables.AddProperties({ MakeStructVariable(OffsetName, TBaseStructure<FVector2D>::Get()) });
	Fixture.ControlRig->CopyExternalVariableDefaultValuesFromCDO();

	Fixture.Propagate();

	const FRigVMExternalVariable OffsetVariable = Fixture.GetOffsetVariable();
	if (TestTrue(TEXT("The compiled rig has the retyped variable"), OffsetVariable.IsValid() && OffsetVariable.GetMemory() != nullptr && OffsetVariable.GetCPPTypeObject() == TBaseStructure<FVector2D>::Get()))
	{
		TestEqual(TEXT("The propagation does not copy the old type into the retyped variable"), *reinterpret_cast<const FVector2D*>(OffsetVariable.GetMemory()), FVector2D::ZeroVector);
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
