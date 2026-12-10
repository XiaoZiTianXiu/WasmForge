// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS
#if WITH_EDITOR

#include "CQTest.h"

#include "Animation/Skeleton.h"
#include "AssetDefinition.h"
#include "AssetDefinitionRegistry.h"
#include "AssetRegistry/AssetData.h"
#include "Editor.h"
#include "Engine/SkeletalMesh.h"
#include "HierarchyTable.h"
#include "HierarchyTableDefaultTypes.h"
#include "MaskProfile/HierarchyTableTypeMask.h"
#include "SkeletonHierarchyTableType.h"
#include "StructUtils/InstancedStruct.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "Toolkits/AssetEditorToolkit.h"
#include "UAF/AbstractSkeleton/AbstractSkeletonLabelBinding.h"
#include "UAF/AbstractSkeleton/AbstractSkeletonLabelCollection.h"
#include "UAF/AbstractSkeleton/AbstractSkeletonSetBinding.h"
#include "UAF/AbstractSkeleton/AbstractSkeletonSetCollection.h"
#include "UAF/BlendMask/UAFAbstractBlendMask.h"
#include "UAF/BlendMask/UAFBlendMask.h"
#include "UAF/BlendMask/UAFSkeletonBlendMask.h"
#include "UAF/BlendProfile/UAFBlendProfile.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"

namespace UE::UAF::Tests::OpenMultipleAssets
{
	template<typename AssetType>
	AssetType* NewTestAsset()
	{
		UPackage* TransientPackage = GetTransientPackage();
		return NewObject<AssetType>(TransientPackage, MakeUniqueObjectName(TransientPackage, AssetType::StaticClass()), RF_Transactional);
	}

	USkeleton* LoadEngineSkeleton()
	{
		USkeletalMesh* SkeletalMesh = LoadObject<USkeletalMesh>(nullptr, TEXT("/Engine/EngineMeshes/SkeletalCube.SkeletalCube"));
		return SkeletalMesh != nullptr ? SkeletalMesh->GetSkeleton() : nullptr;
	}

	// The blend profile and blend mask factories show modal dialogs to pick a skeleton, so a test cannot use them.
	// The Table property is private, so set it through reflection.
	// The caller must then call UpdateHierarchy to build the entries from the skeleton.
	bool SetSkeletonTable(UObject* Asset, USkeleton* Skeleton, const UScriptStruct* ElementType)
	{
		FObjectProperty* TableProperty = FindFProperty<FObjectProperty>(Asset->GetClass(), TEXT("Table"));
		if (TableProperty == nullptr)
		{
			return false;
		}

		FInstancedStruct TableMetadata;
		TableMetadata.InitializeAs<FHierarchyTable_TableType_Skeleton>();
		TableMetadata.GetMutable<FHierarchyTable_TableType_Skeleton>().Skeleton = Skeleton;

		UHierarchyTable* Table = NewObject<UHierarchyTable>(Asset, NAME_None, RF_Transactional);
		Table->Initialize(TableMetadata, ElementType);
		TableProperty->SetObjectPropertyValue_InContainer(Asset, Table);
		return true;
	}
}

// Regression tests for UE-407186.
// The asset editor subsystem gives all selected assets of one class to the asset definition in one call.
// FAssetEditorToolkit::GetEditingObject() checks for exactly one editing object, so each asset must get its own toolkit.
TEST_CLASS(FUAFOpenMultipleAssetsTests, "Animation.UAF.Coverage.Editor.OpenMultipleAssets")
{
	UAssetEditorSubsystem* AssetEditorSubsystem = nullptr;
	TArray<TStrongObjectPtr<UObject>> TestAssets;

	BEFORE_EACH()
	{
		UEditorEngine* EditorEngine = GEditor;
		ASSERT_THAT(IsNotNull(EditorEngine));
		if (EditorEngine != nullptr)
		{
			AssetEditorSubsystem = EditorEngine->GetEditorSubsystem<UAssetEditorSubsystem>();
		}
		ASSERT_THAT(IsNotNull(AssetEditorSubsystem));
	}

	AFTER_EACH()
	{
		if (AssetEditorSubsystem != nullptr)
		{
			for (const TStrongObjectPtr<UObject>& TestAsset : TestAssets)
			{
				AssetEditorSubsystem->CloseAllEditorsForAsset(TestAsset.Get());
			}
		}
		TestAssets.Reset();
	}

	void KeepAlive(UObject* Asset)
	{
		TestAssets.Emplace(Asset);
	}

	// Each asset must have exactly one editor, and two assets must not share an editor.
	void VerifyOneEditorPerAsset(const TArray<UObject*>& Assets)
	{
		TSet<IAssetEditorInstance*> FoundEditors;
		for (UObject* Asset : Assets)
		{
			const TArray<IAssetEditorInstance*> Editors = AssetEditorSubsystem->FindEditorsForAsset(Asset);
			ASSERT_THAT(AreEqual(1, Editors.Num()));

			bool bIsAlreadyInSet = false;
			FoundEditors.Add(Editors[0], &bIsAlreadyInSet);
			ASSERT_THAT(IsFalse(bIsAlreadyInSet));
		}
	}

	// Opens all assets in one call, the same as a multi-select and Edit in the Content Browser.
	void OpenTogetherAndVerify(const TArray<UObject*>& Assets)
	{
		for (UObject* Asset : Assets)
		{
			ASSERT_THAT(IsNotNull(Asset));
			KeepAlive(Asset);
		}

		ASSERT_THAT(IsTrue(AssetEditorSubsystem->OpenEditorForAssets(Assets)));
		VerifyOneEditorPerAsset(Assets);
	}

	TEST_METHOD(Open_Two_Set_Collections)
	{
		using namespace UE::UAF::Tests::OpenMultipleAssets;

		OpenTogetherAndVerify({ NewTestAsset<UAbstractSkeletonSetCollection>(), NewTestAsset<UAbstractSkeletonSetCollection>() });
	}

	TEST_METHOD(Open_Two_Label_Collections)
	{
		using namespace UE::UAF::Tests::OpenMultipleAssets;

		OpenTogetherAndVerify({ NewTestAsset<UAbstractSkeletonLabelCollection>(), NewTestAsset<UAbstractSkeletonLabelCollection>() });
	}

	TEST_METHOD(Open_Two_Set_Bindings)
	{
		using namespace UE::UAF::Tests::OpenMultipleAssets;

		// UAbstractSkeletonSetBindingFactory adds the default attributes to a new set binding.
		UAbstractSkeletonSetBinding* SetBindingA = NewTestAsset<UAbstractSkeletonSetBinding>();
		UAbstractSkeletonSetBinding* SetBindingB = NewTestAsset<UAbstractSkeletonSetBinding>();
		SetBindingA->AddDefaultAttributes();
		SetBindingB->AddDefaultAttributes();

		OpenTogetherAndVerify({ SetBindingA, SetBindingB });
	}

	TEST_METHOD(Open_Two_Label_Bindings)
	{
		using namespace UE::UAF::Tests::OpenMultipleAssets;

		OpenTogetherAndVerify({ NewTestAsset<UAbstractSkeletonLabelBinding>(), NewTestAsset<UAbstractSkeletonLabelBinding>() });
	}

	TEST_METHOD(Open_Two_Blend_Profiles)
	{
		using namespace UE::UAF::Tests::OpenMultipleAssets;

		USkeleton* Skeleton = LoadEngineSkeleton();
		ASSERT_THAT(IsNotNull(Skeleton));

		UUAFBlendProfile* BlendProfileA = NewTestAsset<UUAFBlendProfile>();
		UUAFBlendProfile* BlendProfileB = NewTestAsset<UUAFBlendProfile>();
		ASSERT_THAT(IsTrue(SetSkeletonTable(BlendProfileA, Skeleton, FHierarchyTable_ElementType_Float::StaticStruct())));
		ASSERT_THAT(IsTrue(SetSkeletonTable(BlendProfileB, Skeleton, FHierarchyTable_ElementType_Float::StaticStruct())));

		OpenTogetherAndVerify({ BlendProfileA, BlendProfileB });
	}

	TEST_METHOD(Open_Two_Skeleton_Blend_Masks)
	{
		using namespace UE::UAF::Tests::OpenMultipleAssets;

		USkeleton* Skeleton = LoadEngineSkeleton();
		ASSERT_THAT(IsNotNull(Skeleton));

		UUAFSkeletonBlendMask* BlendMaskA = NewTestAsset<UUAFSkeletonBlendMask>();
		UUAFSkeletonBlendMask* BlendMaskB = NewTestAsset<UUAFSkeletonBlendMask>();
		ASSERT_THAT(IsTrue(SetSkeletonTable(BlendMaskA, Skeleton, FHierarchyTable_ElementType_Mask::StaticStruct())));
		ASSERT_THAT(IsTrue(SetSkeletonTable(BlendMaskB, Skeleton, FHierarchyTable_ElementType_Mask::StaticStruct())));
		BlendMaskA->UpdateHierarchy();
		BlendMaskB->UpdateHierarchy();

		OpenTogetherAndVerify({ BlendMaskA, BlendMaskB });
	}

	TEST_METHOD(Open_Two_Abstract_Blend_Masks)
	{
		using namespace UE::UAF::Tests::OpenMultipleAssets;

		// Match UUAFBlendMaskFactory, which requires a set collection for an abstract mask.
		UAbstractSkeletonSetCollection* SetCollection = NewTestAsset<UAbstractSkeletonSetCollection>();
		KeepAlive(SetCollection);

		UUAFAbstractBlendMask* BlendMaskA = NewTestAsset<UUAFAbstractBlendMask>();
		UUAFAbstractBlendMask* BlendMaskB = NewTestAsset<UUAFAbstractBlendMask>();
		BlendMaskA->SetSetCollection(SetCollection);
		BlendMaskB->SetSetCollection(SetCollection);

		OpenTogetherAndVerify({ BlendMaskA, BlendMaskB });
	}

	// The asset editor subsystem opens assets of different classes one at a time.
	// Call the blend mask asset definition directly, because it must also handle a list with both mask types.
	TEST_METHOD(Open_Mixed_Blend_Masks_Through_Asset_Definition)
	{
		using namespace UE::UAF::Tests::OpenMultipleAssets;

		USkeleton* Skeleton = LoadEngineSkeleton();
		ASSERT_THAT(IsNotNull(Skeleton));

		UAbstractSkeletonSetCollection* SetCollection = NewTestAsset<UAbstractSkeletonSetCollection>();
		KeepAlive(SetCollection);

		UUAFSkeletonBlendMask* SkeletonBlendMask = NewTestAsset<UUAFSkeletonBlendMask>();
		ASSERT_THAT(IsTrue(SetSkeletonTable(SkeletonBlendMask, Skeleton, FHierarchyTable_ElementType_Mask::StaticStruct())));
		SkeletonBlendMask->UpdateHierarchy();
		KeepAlive(SkeletonBlendMask);

		UUAFAbstractBlendMask* AbstractBlendMask = NewTestAsset<UUAFAbstractBlendMask>();
		AbstractBlendMask->SetSetCollection(SetCollection);
		KeepAlive(AbstractBlendMask);

		const UAssetDefinitionRegistry* AssetDefinitionRegistry = UAssetDefinitionRegistry::Get();
		ASSERT_THAT(IsNotNull(AssetDefinitionRegistry));
		const UAssetDefinition* AssetDefinition = AssetDefinitionRegistry->GetAssetDefinitionForClass(UUAFBlendMask::StaticClass());
		ASSERT_THAT(IsNotNull(AssetDefinition));

		// Put the abstract mask first.
		// A toolkit that reads the first asset of the list then gets the wrong mask type.
		const TArray<FAssetData> AssetDataList = { FAssetData(AbstractBlendMask), FAssetData(SkeletonBlendMask) };
		FAssetOpenArgs OpenArgs;
		OpenArgs.Assets = AssetDataList;
		OpenArgs.OpenMethod = EAssetOpenMethod::Edit;
		AssetDefinition->OpenAssets(OpenArgs);

		VerifyOneEditorPerAsset({ AbstractBlendMask, SkeletonBlendMask });
	}
};

#endif // WITH_EDITOR
#endif // WITH_DEV_AUTOMATION_TESTS
