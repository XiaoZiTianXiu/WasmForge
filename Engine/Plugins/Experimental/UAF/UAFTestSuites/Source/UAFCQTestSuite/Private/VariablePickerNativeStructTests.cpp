// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS
#if WITH_EDITOR

#include "CQTest.h"
#include "Algo/Count.h"
#include "AnimNextRigVMAssetEditorData.h"
#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetToolsModule.h"
#include "Entries/AnimNextVariableEntry.h"
#include "Factories/Factory.h"
#include "IAssetTools.h"
#include "Module/AnimNextModule.h"
#include "Module/AnimNextModuleFactory.h"
#include "Modules/ModuleManager.h"
#include "NativeInputVariableTestTypes.h"
#include "ObjectTools.h"
#include "UAFTestsUtilities.h"
#include "UncookedOnlyUtils.h"
#include "UObject/Class.h"
#include "UObject/Package.h"
#include "Variables/AnimNextSharedVariables.h"
#include "Variables/AnimNextSharedVariablesFactory.h"
#include "Variables/AnimNextSoftVariableReference.h"
#include "Variables/AnimNextVariableReference.h"
#include "Variables/IAnimNextRigVMVariableInterface.h"
#include "Variables/VariablePickerArgs.h"
#include "Variables/VariablePickerContainers.h"

namespace UE::UAF::Tests
{

// The picker must offer native shared variables struct members under their struct, so a picked reference resolves.
TEST_CLASS(FVariablePickerNativeStructTests, "Animation.UAF.Editor.VariablePicker.NativeStruct")
{
	TArray<UObject*> CreatedAssets;
	UUAFSystem* System = nullptr;

	static constexpr const TCHAR* NativeInputName = TEXT("NativeInput");
	static constexpr const TCHAR* NativeInternalName = TEXT("NativeInternal");
	static constexpr const TCHAR* OwnName = TEXT("Own");

	BEFORE_EACH()
	{
		CreateSystem({ InputStruct(), InternalStruct() }, System);
		ASSERT_THAT(IsNotNull(System));
	}

	AFTER_EACH()
	{
		// Referencing assets go first so nothing still uses an asset when it is deleted.
		bool bDeletedAll = true;
		for (int32 AssetIndex = CreatedAssets.Num() - 1; AssetIndex >= 0; --AssetIndex)
		{
			bDeletedAll &= ObjectTools::DeleteSingleObject(CreatedAssets[AssetIndex]);
		}
		CreatedAssets.Reset();
		System = nullptr;
		ASSERT_THAT(IsTrue(bDeletedAll));
	}

	static const UScriptStruct* InputStruct()
	{
		return FUAFTestNativeInputSharedVariables::StaticStruct();
	}

	static const UScriptStruct* InternalStruct()
	{
		return FUAFTestNativeInternalSharedVariables::StaticStruct();
	}

	UObject* CreateAsset(UFactory* InFactory, UClass* InClass, const TCHAR* InBaseName)
	{
		IAssetTools& AssetTools = FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools").Get();
		FString PackageName;
		FString AssetName;
		AssetTools.CreateUniqueAssetName(TEXT("/Game/"), InBaseName, PackageName, AssetName);
		UObject* Asset = InFactory->FactoryCreateNew(InClass, CreatePackage(*PackageName), FName(AssetName), RF_Public | RF_Standalone, nullptr, GWarn);
		if (Asset != nullptr)
		{
			CreatedAssets.Add(Asset);
		}
		return Asset;
	}

	// Gives the system an Internal float named Own and an entry per struct.
	// Registers it after the edits so the asset registry tags include them.
	void CreateSystem(TConstArrayView<const UScriptStruct*> InStructs, UUAFSystem*& OutSystem, UUAFSharedVariables* InSharedVariables = nullptr)
	{
		OutSystem = Cast<UUAFSystem>(CreateAsset(NewObject<UUAFSystemFactory>(), UUAFSystem::StaticClass(), TEXT("VariablePickerNativeStructSystem")));
		ASSERT_THAT(IsNotNull(OutSystem));

		IUAFRigVMVariableInterface* Own = UAFTestsUtilities::AddVariable(OutSystem, FAnimNextParamType::GetType<float>(), OwnName, TEXT("1.0"));
		ASSERT_THAT(IsNotNull(Own));
		ASSERT_THAT(IsTrue(Own->SetVariableScope(EUAFVariableScope::Internal)));

		UUAFRigVMAssetEditorData* EditorData = UncookedOnly::FUtils::GetEditorData<UUAFRigVMAssetEditorData>(OutSystem);
		for (const UScriptStruct* Struct : InStructs)
		{
			ASSERT_THAT(IsNotNull(EditorData->AddSharedVariablesStruct(Struct, false, false)));
		}
		if (InSharedVariables != nullptr)
		{
			ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddSharedVariables(OutSystem, InSharedVariables)));
		}
		FAssetRegistryModule::AssetCreated(OutSystem);
	}

	// Returns the containers that offer InName and belong to the test assets or InStruct.
	TArray<const Editor::FVariablePickerContainer*> FindContainersOffering(const TArray<Editor::FVariablePickerContainer>& InContainers, FName InName, const UScriptStruct* InStruct) const
	{
		const FSoftObjectPath StructPath(InStruct);
		TArray<const Editor::FVariablePickerContainer*> Result;
		for (const Editor::FVariablePickerContainer& Container : InContainers)
		{
			const bool bOwnedByTest = Container.OwnerPath == StructPath || CreatedAssets.ContainsByPredicate([&Container](const UObject* InAsset)
			{
				return Container.OwnerPath == FSoftObjectPath(InAsset);
			});
			if (bOwnedByTest && Container.PropertyBag->FindPropertyDescByName(InName) != nullptr)
			{
				Result.Add(&Container);
			}
		}
		return Result;
	}

	static int32 CountContainersOwnedBy(const TArray<Editor::FVariablePickerContainer>& InContainers, const FSoftObjectPath& InOwnerPath)
	{
		return Algo::CountIf(InContainers, [&InOwnerPath](const Editor::FVariablePickerContainer& InContainer)
		{
			return InContainer.OwnerPath == InOwnerPath;
		});
	}

	void TestOfferedByStruct(const TArray<Editor::FVariablePickerContainer>& InContainers, FName InName, const UScriptStruct* InStruct)
	{
		const TArray<const Editor::FVariablePickerContainer*> Offering = FindContainersOffering(InContainers, InName, InStruct);
		ASSERT_THAT(AreEqual(1, Offering.Num()));
		ASSERT_THAT(AreEqual(FSoftObjectPath(InStruct).ToString(), Offering[0]->OwnerPath.ToString()));
		ASSERT_THAT(IsFalse(Offering[0]->AssetData.IsValid()));

		const FAnimNextVariableReference Reference(FAnimNextSoftVariableReference::FromName(InName, Offering[0]->OwnerPath));
		ASSERT_THAT(IsNotNull(Reference.ResolveProperty()));
	}

	TEST_METHOD(Default_Picker_Offers_Input_And_Internal_Members_Under_Their_Struct)
	{
		const TArray<Editor::FVariablePickerContainer> Containers = Editor::GatherVariablePickerContainers(Editor::FVariablePickerArgs());

		TestOfferedByStruct(Containers, NativeInputName, InputStruct());
		TestOfferedByStruct(Containers, NativeInternalName, InternalStruct());
	}

	TEST_METHOD(Default_Picker_Offers_Asset_Variables_Under_The_Asset)
	{
		const TArray<Editor::FVariablePickerContainer> Containers = Editor::GatherVariablePickerContainers(Editor::FVariablePickerArgs());

		const TArray<const Editor::FVariablePickerContainer*> Offering = FindContainersOffering(Containers, OwnName, InputStruct());
		ASSERT_THAT(AreEqual(1, Offering.Num()));
		ASSERT_THAT(AreEqual(FSoftObjectPath(System).ToString(), Offering[0]->OwnerPath.ToString()));
		ASSERT_THAT(IsTrue(Offering[0]->AssetData.IsValid()));
		ASSERT_THAT(IsNull(Offering[0]->PropertyBag->FindPropertyDescByName(NativeInputName)));
		ASSERT_THAT(IsNull(Offering[0]->PropertyBag->FindPropertyDescByName(NativeInternalName)));
	}

	TEST_METHOD(Input_Picker_Offers_Only_Input_Members)
	{
		Editor::FVariablePickerArgs Args;
		Args.OnGetIncludeExcludeFilter = Editor::FOnGetIncludeExcludeFilter::CreateLambda([](EAnimNextExportedVariableFlags& OutFlagInclusionFilter, EAnimNextExportedVariableFlags& OutFlagExclusionFilter)
		{
			OutFlagInclusionFilter = EAnimNextExportedVariableFlags::Declared | EAnimNextExportedVariableFlags::Input;
			OutFlagExclusionFilter = EAnimNextExportedVariableFlags::Referenced;
		});

		const TArray<Editor::FVariablePickerContainer> Containers = Editor::GatherVariablePickerContainers(Args);

		TestOfferedByStruct(Containers, NativeInputName, InputStruct());
		ASSERT_THAT(IsTrue(FindContainersOffering(Containers, NativeInternalName, InternalStruct()).IsEmpty()));
	}

	TEST_METHOD(Struct_Used_By_Two_Assets_Is_Offered_In_One_Container)
	{
		UUAFSystem* OtherSystem = nullptr;
		CreateSystem({ InternalStruct() }, OtherSystem);
		ASSERT_THAT(IsNotNull(OtherSystem));

		const TArray<Editor::FVariablePickerContainer> Containers = Editor::GatherVariablePickerContainers(Editor::FVariablePickerArgs());

		ASSERT_THAT(AreEqual(1, CountContainersOwnedBy(Containers, FSoftObjectPath(InternalStruct()))));
		TestOfferedByStruct(Containers, NativeInternalName, InternalStruct());
	}

	TEST_METHOD(Type_Filter_Omits_Struct_Without_Pickable_Members)
	{
		Editor::FVariablePickerArgs Args;
		Args.CompatibleTypes = { FAnimNextParamType::GetType<UObject*>() };
		TArray<Editor::FVariablePickerContainer> Containers = Editor::GatherVariablePickerContainers(Args);
		ASSERT_THAT(AreEqual(0, CountContainersOwnedBy(Containers, FSoftObjectPath(InputStruct()))));
		ASSERT_THAT(AreEqual(0, CountContainersOwnedBy(Containers, FSoftObjectPath(InternalStruct()))));

		Args.CompatibleTypes = { FAnimNextParamType::GetType<float>() };
		Containers = Editor::GatherVariablePickerContainers(Args);
		ASSERT_THAT(AreEqual(1, CountContainersOwnedBy(Containers, FSoftObjectPath(InputStruct()))));
		ASSERT_THAT(AreEqual(1, CountContainersOwnedBy(Containers, FSoftObjectPath(InternalStruct()))));
	}

	TEST_METHOD(Variable_Filter_Receives_Struct_Owned_Reference)
	{
		TArray<FAnimNextSoftVariableReference> Filtered;
		Editor::FVariablePickerArgs Args;
		Args.OnFilterVariable = Editor::FOnFilterVariable::CreateLambda([&Filtered](const FAnimNextSoftVariableReference& InReference)
		{
			Filtered.Add(InReference);
			return Editor::EFilterVariableResult::Include;
		});

		const TArray<Editor::FVariablePickerContainer> Containers = Editor::GatherVariablePickerContainers(Args);

		ASSERT_THAT(IsTrue(Filtered.Contains(FAnimNextSoftVariableReference::FromName(NativeInputName, FSoftObjectPath(InputStruct())))));
		ASSERT_THAT(IsFalse(Filtered.Contains(FAnimNextSoftVariableReference::FromName(NativeInputName, FSoftObjectPath(System)))));
	}

	TEST_METHOD(Context_Filter_Accepts_Asset_And_Used_Struct_Members_Only)
	{
		UUAFSystem* InputOnlySystem = nullptr;
		CreateSystem({ InputStruct() }, InputOnlySystem);
		ASSERT_THAT(IsNotNull(InputOnlySystem));

		const TArray<TWeakObjectPtr<const UUAFRigVMAsset>> ContextAssets = { TWeakObjectPtr<const UUAFRigVMAsset>(), InputOnlySystem };
		const FAnimNextSoftVariableReference InputReference = FAnimNextSoftVariableReference::FromName(NativeInputName, FSoftObjectPath(InputStruct()));
		const FAnimNextSoftVariableReference InternalReference = FAnimNextSoftVariableReference::FromName(NativeInternalName, FSoftObjectPath(InternalStruct()));
		ASSERT_THAT(IsTrue(Editor::IsVariableOwnedByAssets(InputReference, ContextAssets)));
		ASSERT_THAT(IsFalse(Editor::IsVariableOwnedByAssets(InternalReference, ContextAssets)));
		ASSERT_THAT(IsTrue(Editor::IsVariableOwnedByAssets(FAnimNextSoftVariableReference::FromName(OwnName, FSoftObjectPath(InputOnlySystem)), ContextAssets)));
		ASSERT_THAT(IsFalse(Editor::IsVariableOwnedByAssets(FAnimNextSoftVariableReference::FromName(OwnName, FSoftObjectPath(System)), ContextAssets)));

		// Asset registry entries reach structs only through loaded assets.
		const TArray<FAssetData> ContextAssetData = { FAssetData(InputOnlySystem) };
		ASSERT_THAT(IsTrue(Editor::IsVariableOwnedByAssets(InputReference, ContextAssetData)));
		ASSERT_THAT(IsFalse(Editor::IsVariableOwnedByAssets(InternalReference, ContextAssetData)));
	}

	TEST_METHOD(Context_Filter_Accepts_Struct_Reached_Through_Shared_Variables)
	{
		UUAFSharedVariables* SharedVariables = Cast<UUAFSharedVariables>(CreateAsset(NewObject<UUAFSharedVariablesFactory>(), UUAFSharedVariables::StaticClass(), TEXT("VariablePickerNativeStructShared")));
		ASSERT_THAT(IsNotNull(SharedVariables));
		ASSERT_THAT(IsNotNull(UncookedOnly::FUtils::GetEditorData<UUAFRigVMAssetEditorData>(SharedVariables)->AddSharedVariablesStruct(InternalStruct(), false, false)));
		UUAFSystem* BridgedSystem = nullptr;
		CreateSystem(TConstArrayView<const UScriptStruct*>(), BridgedSystem, SharedVariables);
		ASSERT_THAT(IsNotNull(BridgedSystem));

		const TArray<TWeakObjectPtr<const UUAFRigVMAsset>> ContextAssets = { BridgedSystem };
		const FAnimNextSoftVariableReference InternalReference = FAnimNextSoftVariableReference::FromName(NativeInternalName, FSoftObjectPath(InternalStruct()));
		ASSERT_THAT(IsTrue(Editor::IsVariableOwnedByAssets(InternalReference, ContextAssets)));
	}
};

}

#endif // WITH_EDITOR
#endif // WITH_DEV_AUTOMATION_TESTS
