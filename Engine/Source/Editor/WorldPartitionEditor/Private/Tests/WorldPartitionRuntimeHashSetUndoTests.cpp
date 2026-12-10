// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Containers/Set.h"
#include "Editor.h"
#include "FileHelpers.h"
#include "HAL/FileManager.h"
#include "IDetailTreeNode.h"
#include "IPropertyRowGenerator.h"
#include "Misc/Guid.h"
#include "Misc/PackageName.h"
#include "Misc/ScopeExit.h"
#include "Modules/ModuleManager.h"
#include "PropertyEditorModule.h"
#include "PropertyHandle.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/UnrealType.h"
#include "WorldPartition/RuntimeHashSet/RuntimePartitionLHGrid.h"
#include "WorldPartition/RuntimeHashSet/WorldPartitionRuntimeHashSet.h"
#include "WorldPartition/WorldPartition.h"

#define TEST_NAME_ROOT "System.Engine.WorldPartition.RuntimeHashSet"

namespace WorldPartitionRuntimeHashSetUndoTests
{
	const FName MainPartitionName("MainPartition");
	const FVector EditedOrigin(12800.0, 0.0, 0.0);

	UWorldPartitionRuntimeHashSet* GetRuntimeHashSet(UWorld* InWorld)
	{
		UWorldPartition* WorldPartition = InWorld ? InWorld->GetWorldPartition() : nullptr;
		return WorldPartition ? Cast<UWorldPartitionRuntimeHashSet>(WorldPartition->RuntimeHash) : nullptr;
	}

	UWorldPartitionRuntimeHashSet* NewPartitionedMap()
	{
		TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
		return GetRuntimeHashSet(GEditor->NewMap(true));
	}

	void NewBlankMap()
	{
		TGuardValue<bool> UnattendedScriptGuard(GIsRunningUnattendedScript, true);
		GEditor->NewMap(false);
	}

	const TArray<FRuntimePartitionDesc>& GetRuntimePartitions(const UWorldPartitionRuntimeHashSet* InRuntimeHashSet)
	{
		const FArrayProperty* RuntimePartitionsProperty = FindFProperty<FArrayProperty>(UWorldPartitionRuntimeHashSet::StaticClass(), FName("RuntimePartitions"));
		check(RuntimePartitionsProperty);
		return *RuntimePartitionsProperty->ContainerPtrToValuePtr<TArray<FRuntimePartitionDesc>>(InRuntimeHashSet);
	}

	FVector GetOrigin(const URuntimePartition* InRuntimePartition)
	{
		const FStructProperty* OriginProperty = FindFProperty<FStructProperty>(URuntimePartitionLHGrid::StaticClass(), FName("Origin"));
		check(OriginProperty);
		return *OriginProperty->ContainerPtrToValuePtr<FVector>(InRuntimePartition);
	}

	TArray<const URuntimePartition*> GetGridHLODPartitions(const FRuntimePartitionDesc& InRuntimePartitionDesc)
	{
		TArray<const URuntimePartition*> GridHLODPartitions;
		for (const FRuntimePartitionHLODSetup& HLODSetup : InRuntimePartitionDesc.HLODSetups)
		{
			if (HLODSetup.PartitionLayer && HLODSetup.PartitionLayer->IsA<URuntimePartitionLHGrid>())
			{
				GridHLODPartitions.Add(HLODSetup.PartitionLayer);
			}
		}
		return GridHLODPartitions;
	}

	void TestOrigins(FAutomationTestBase& InTest, const FString& InWhen, const UWorldPartitionRuntimeHashSet* InRuntimeHashSet, const FVector& InExpectedOrigin)
	{
		const FRuntimePartitionDesc& RuntimePartitionDesc = GetRuntimePartitions(InRuntimeHashSet)[0];
		InTest.TestEqual(FString::Printf(TEXT("Main partition origin %s"), *InWhen), GetOrigin(RuntimePartitionDesc.MainLayer), InExpectedOrigin);
		for (const URuntimePartition* GridHLODPartition : GetGridHLODPartitions(RuntimePartitionDesc))
		{
			InTest.TestEqual(FString::Printf(TEXT("HLOD partition origin %s"), *InWhen), GetOrigin(GridHLODPartition), InExpectedOrigin);
		}
	}

	TSharedPtr<IPropertyHandle> FindPropertyHandle(const TArray<TSharedRef<IDetailTreeNode>>& InNodes, FName InPropertyName)
	{
		for (const TSharedRef<IDetailTreeNode>& Node : InNodes)
		{
			TSharedPtr<IPropertyHandle> Handle = Node->CreatePropertyHandle();
			if (Handle.IsValid() && Handle->GetProperty() && (Handle->GetProperty()->GetFName() == InPropertyName))
			{
				return Handle;
			}

			TArray<TSharedRef<IDetailTreeNode>> Children;
			Node->GetChildren(Children, true);
			if (TSharedPtr<IPropertyHandle> FoundHandle = FindPropertyHandle(Children, InPropertyName))
			{
				return FoundHandle;
			}
		}
		return nullptr;
	}

	// Edits made through these handles take the details panel's path: one transaction, with PreEditChange and PostEditChange on the edited object and then on each outer object
	TSharedPtr<IPropertyHandle> GetFirstRuntimePartitionHandle(const TSharedRef<IPropertyRowGenerator>& InRowGenerator)
	{
		TSharedPtr<IPropertyHandle> RuntimePartitionsHandle = FindPropertyHandle(InRowGenerator->GetRootTreeNodes(), FName("RuntimePartitions"));
		TSharedPtr<IPropertyHandleArray> RuntimePartitionsArrayHandle = RuntimePartitionsHandle.IsValid() ? RuntimePartitionsHandle->AsArray() : nullptr;
		return RuntimePartitionsArrayHandle.IsValid() ? RuntimePartitionsArrayHandle->GetElement(0).ToSharedPtr() : nullptr;
	}

	TSharedRef<IPropertyRowGenerator> MakeRowGenerator(UWorldPartitionRuntimeHashSet* InRuntimeHashSet)
	{
		FPropertyEditorModule& PropertyEditorModule = FModuleManager::LoadModuleChecked<FPropertyEditorModule>("PropertyEditor");
		TSharedRef<IPropertyRowGenerator> RowGenerator = PropertyEditorModule.CreatePropertyRowGenerator(FPropertyRowGeneratorArgs());
		RowGenerator->SetObjects({ InRuntimeHashSet });
		return RowGenerator;
	}

	bool TestUndoRedoMainPartitionOriginEdit(FAutomationTestBase& InTest, UWorldPartitionRuntimeHashSet* InRuntimeHashSet)
	{
		const TArray<FRuntimePartitionDesc>& RuntimePartitions = GetRuntimePartitions(InRuntimeHashSet);
		if (!InTest.TestTrue(TEXT("The main partition has grid HLOD partitions"), !RuntimePartitions.IsEmpty() && !GetGridHLODPartitions(RuntimePartitions[0]).IsEmpty())
			|| !InTest.TestTrue(TEXT("The main partition is a grid"), RuntimePartitions[0].MainLayer && RuntimePartitions[0].MainLayer->IsA<URuntimePartitionLHGrid>()))
		{
			return false;
		}
		TestOrigins(InTest, TEXT("before the edit"), InRuntimeHashSet, FVector::ZeroVector);

		TSharedRef<IPropertyRowGenerator> RowGenerator = MakeRowGenerator(InRuntimeHashSet);
		TSharedPtr<IPropertyHandle> RuntimePartitionHandle = GetFirstRuntimePartitionHandle(RowGenerator);
		TSharedPtr<IPropertyHandle> MainLayerHandle = RuntimePartitionHandle.IsValid() ? RuntimePartitionHandle->GetChildHandle(GET_MEMBER_NAME_CHECKED(FRuntimePartitionDesc, MainLayer), false) : nullptr;
		TSharedPtr<IPropertyHandle> OriginHandle = MainLayerHandle.IsValid() ? MainLayerHandle->GetChildHandle(FName("Origin")) : nullptr;
		// Like typing in one field of the details panel; setting the whole vector edits each component in its own transaction
		TSharedPtr<IPropertyHandle> OriginXHandle = OriginHandle.IsValid() ? OriginHandle->GetChildHandle(GET_MEMBER_NAME_CHECKED(FVector, X), false) : nullptr;
		if (!InTest.TestTrue(TEXT("Origin X property handle"), OriginXHandle.IsValid()))
		{
			return false;
		}

		InTest.TestTrue(TEXT("Set the origin"), OriginXHandle->SetValue(EditedOrigin.X) == FPropertyAccess::Success);
		TestOrigins(InTest, TEXT("after the edit"), InRuntimeHashSet, EditedOrigin);

		GEditor->UndoTransaction();
		TestOrigins(InTest, TEXT("after undo"), InRuntimeHashSet, FVector::ZeroVector);

		GEditor->RedoTransaction();
		TestOrigins(InTest, TEXT("after redo"), InRuntimeHashSet, EditedOrigin);
		return true;
	}
}

using namespace WorldPartitionRuntimeHashSetUndoTests;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldPartitionRuntimeHashSetUndoMainPartitionEditTest, TEST_NAME_ROOT ".UndoMainPartitionEdit", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FWorldPartitionRuntimeHashSetUndoMainPartitionEditTest::RunTest(const FString& Parameters)
{
	ON_SCOPE_EXIT
	{
		NewBlankMap();
	};

	UWorldPartitionRuntimeHashSet* RuntimeHashSet = NewPartitionedMap();
	if (!TestNotNull(TEXT("Runtime hash set of a new partitioned map"), RuntimeHashSet))
	{
		return false;
	}

	return TestUndoRedoMainPartitionOriginEdit(*this, RuntimeHashSet);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldPartitionRuntimeHashSetUndoRuntimePartitionRenameTest, TEST_NAME_ROOT ".UndoRuntimePartitionRename", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FWorldPartitionRuntimeHashSetUndoRuntimePartitionRenameTest::RunTest(const FString& Parameters)
{
	ON_SCOPE_EXIT
	{
		NewBlankMap();
	};

	UWorldPartitionRuntimeHashSet* RuntimeHashSet = NewPartitionedMap();
	if (!TestNotNull(TEXT("Runtime hash set of a new partitioned map"), RuntimeHashSet))
	{
		return false;
	}

	TSharedRef<IPropertyRowGenerator> RowGenerator = MakeRowGenerator(RuntimeHashSet);
	TSharedPtr<IPropertyHandle> RuntimePartitionHandle = GetFirstRuntimePartitionHandle(RowGenerator);
	TSharedPtr<IPropertyHandle> NameHandle = RuntimePartitionHandle.IsValid() ? RuntimePartitionHandle->GetChildHandle(GET_MEMBER_NAME_CHECKED(FRuntimePartitionDesc, Name), false) : nullptr;
	if (!TestTrue(TEXT("Runtime partition name property handle"), NameHandle.IsValid()))
	{
		return false;
	}

	const FName NewName("Renamed");
	TestTrue(TEXT("Rename the runtime partition"), NameHandle->SetValue(NewName) == FPropertyAccess::Success);
	TestEqual(TEXT("Runtime partition name after the rename"), GetRuntimePartitions(RuntimeHashSet)[0].Name, NewName);
	TestEqual(TEXT("Main partition name after the rename"), GetRuntimePartitions(RuntimeHashSet)[0].MainLayer->Name, NewName);

	GEditor->UndoTransaction();
	TestEqual(TEXT("Runtime partition name after undo"), GetRuntimePartitions(RuntimeHashSet)[0].Name, MainPartitionName);
	TestEqual(TEXT("Main partition name after undo"), GetRuntimePartitions(RuntimeHashSet)[0].MainLayer->Name, MainPartitionName);

	GEditor->RedoTransaction();
	TestEqual(TEXT("Runtime partition name after redo"), GetRuntimePartitions(RuntimeHashSet)[0].Name, NewName);
	TestEqual(TEXT("Main partition name after redo"), GetRuntimePartitions(RuntimeHashSet)[0].MainLayer->Name, NewName);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldPartitionRuntimeHashSetUndoHLODSetupRenameTest, TEST_NAME_ROOT ".UndoHLODSetupRename", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FWorldPartitionRuntimeHashSetUndoHLODSetupRenameTest::RunTest(const FString& Parameters)
{
	ON_SCOPE_EXIT
	{
		NewBlankMap();
	};

	UWorldPartitionRuntimeHashSet* RuntimeHashSet = NewPartitionedMap();
	if (!TestNotNull(TEXT("Runtime hash set of a new partitioned map"), RuntimeHashSet)
		|| !TestTrue(TEXT("The main partition has an HLOD setup"), !GetRuntimePartitions(RuntimeHashSet).IsEmpty() && !GetRuntimePartitions(RuntimeHashSet)[0].HLODSetups.IsEmpty()))
	{
		return false;
	}

	TSharedRef<IPropertyRowGenerator> RowGenerator = MakeRowGenerator(RuntimeHashSet);
	TSharedPtr<IPropertyHandle> RuntimePartitionHandle = GetFirstRuntimePartitionHandle(RowGenerator);
	TSharedPtr<IPropertyHandle> HLODSetupsHandle = RuntimePartitionHandle.IsValid() ? RuntimePartitionHandle->GetChildHandle(GET_MEMBER_NAME_CHECKED(FRuntimePartitionDesc, HLODSetups), false) : nullptr;
	TSharedPtr<IPropertyHandleArray> HLODSetupsArrayHandle = HLODSetupsHandle.IsValid() ? HLODSetupsHandle->AsArray() : nullptr;
	TSharedPtr<IPropertyHandle> HLODSetupNameHandle = HLODSetupsArrayHandle.IsValid() ? HLODSetupsArrayHandle->GetElement(0)->GetChildHandle(GET_MEMBER_NAME_CHECKED(FRuntimePartitionHLODSetup, Name), false) : nullptr;
	if (!TestTrue(TEXT("HLOD setup name property handle"), HLODSetupNameHandle.IsValid()))
	{
		return false;
	}

	const FName OldName = GetRuntimePartitions(RuntimeHashSet)[0].HLODSetups[0].Name;
	const FName NewName("RenamedHLOD");
	TestTrue(TEXT("Rename the HLOD setup"), HLODSetupNameHandle->SetValue(NewName) == FPropertyAccess::Success);
	TestEqual(TEXT("HLOD partition name after the rename"), GetRuntimePartitions(RuntimeHashSet)[0].HLODSetups[0].PartitionLayer->Name, NewName);

	GEditor->UndoTransaction();
	TestEqual(TEXT("HLOD setup name after undo"), GetRuntimePartitions(RuntimeHashSet)[0].HLODSetups[0].Name, OldName);
	TestEqual(TEXT("HLOD partition name after undo"), GetRuntimePartitions(RuntimeHashSet)[0].HLODSetups[0].PartitionLayer->Name, OldName);

	GEditor->RedoTransaction();
	TestEqual(TEXT("HLOD partition name after redo"), GetRuntimePartitions(RuntimeHashSet)[0].HLODSetups[0].PartitionLayer->Name, NewName);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldPartitionRuntimeHashSetUndoOnOldMapTest, TEST_NAME_ROOT ".UndoOnMapSavedWithNonTransactionalPartitions", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FWorldPartitionRuntimeHashSetUndoOnOldMapTest::RunTest(const FString& Parameters)
{
	const FString FolderPackageName = FString::Printf(TEXT("/Game/WorldPartitionTests/RuntimeHashSetUndo_%s"), *FGuid::NewGuid().ToString());
	const FString MapPackageName = FolderPackageName + TEXT("/OldMap");
	ON_SCOPE_EXIT
	{
		NewBlankMap();
		CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);

		const FString FolderRelativePath = FolderPackageName.RightChop(FString(TEXT("/Game")).Len());
		const TArray<FString> FoldersToDelete = { FolderPackageName, TEXT("/Game/__ExternalActors__") + FolderRelativePath, TEXT("/Game/__ExternalObjects__") + FolderRelativePath };
		for (const FString& FolderToDelete : FoldersToDelete)
		{
			IFileManager::Get().DeleteDirectory(*FPackageName::LongPackageNameToFilename(FolderToDelete), false, true);
		}
	};

	UWorldPartitionRuntimeHashSet* RuntimeHashSet = NewPartitionedMap();
	if (!TestNotNull(TEXT("Runtime hash set of a new partitioned map"), RuntimeHashSet))
	{
		return false;
	}

	// Maps saved before runtime partitions were created transactional load without the flag
	for (const FRuntimePartitionDesc& RuntimePartitionDesc : GetRuntimePartitions(RuntimeHashSet))
	{
		RuntimePartitionDesc.MainLayer->ClearFlags(RF_Transactional);
		for (const FRuntimePartitionHLODSetup& HLODSetup : RuntimePartitionDesc.HLODSetups)
		{
			HLODSetup.PartitionLayer->ClearFlags(RF_Transactional);
		}
	}

	if (!TestTrue(TEXT("Save the map"), UEditorLoadingAndSavingUtils::SaveMap(RuntimeHashSet->GetTypedOuter<UWorld>(), MapPackageName)))
	{
		return false;
	}
	NewBlankMap();
	CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);

	RuntimeHashSet = GetRuntimeHashSet(UEditorLoadingAndSavingUtils::LoadMap(MapPackageName));
	if (!TestNotNull(TEXT("Runtime hash set of the loaded map"), RuntimeHashSet))
	{
		return false;
	}

	return TestUndoRedoMainPartitionOriginEdit(*this, RuntimeHashSet);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldPartitionRuntimeHashSetGridPreviewTest, TEST_NAME_ROOT ".GridPreviewDoesNotDirtyTheMap", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FWorldPartitionRuntimeHashSetGridPreviewTest::RunTest(const FString& Parameters)
{
	ON_SCOPE_EXIT
	{
		NewBlankMap();
	};

	UWorldPartitionRuntimeHashSet* RuntimeHashSet = NewPartitionedMap();
	if (!TestNotNull(TEXT("Runtime hash set of a new partitioned map"), RuntimeHashSet))
	{
		return false;
	}

	TSharedRef<IPropertyRowGenerator> RowGenerator = MakeRowGenerator(RuntimeHashSet);
	TSharedPtr<IPropertyHandle> RuntimePartitionHandle = GetFirstRuntimePartitionHandle(RowGenerator);
	TSharedPtr<IPropertyHandle> MainLayerHandle = RuntimePartitionHandle.IsValid() ? RuntimePartitionHandle->GetChildHandle(GET_MEMBER_NAME_CHECKED(FRuntimePartitionDesc, MainLayer), false) : nullptr;
	TSharedPtr<IPropertyHandle> ShowGridPreviewHandle = MainLayerHandle.IsValid() ? MainLayerHandle->GetChildHandle(FName("bShowGridPreview")) : nullptr;
	if (!TestTrue(TEXT("Grid preview property handle"), ShowGridPreviewHandle.IsValid()))
	{
		return false;
	}

	UPackage* MapPackage = RuntimeHashSet->GetPackage();
	MapPackage->SetDirtyFlag(false);
	TestTrue(TEXT("Show the grid preview"), ShowGridPreviewHandle->SetValue(true) == FPropertyAccess::Success);
	TestFalse(TEXT("The map is dirty after showing the grid preview"), MapPackage->IsDirty());
	ShowGridPreviewHandle->SetValue(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldPartitionRuntimeHashSetNewHLODSetupNameTest, TEST_NAME_ROOT ".NewHLODSetupGetsAnUnusedName", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FWorldPartitionRuntimeHashSetNewHLODSetupNameTest::RunTest(const FString& Parameters)
{
	ON_SCOPE_EXIT
	{
		NewBlankMap();
	};

	UWorldPartitionRuntimeHashSet* RuntimeHashSet = NewPartitionedMap();
	if (!TestNotNull(TEXT("Runtime hash set of a new partitioned map"), RuntimeHashSet))
	{
		return false;
	}

	// The first setup change appends the non-spatially loaded setup, which moves where the details panel adds its next setup
	TestTrue(TEXT("Add an HLOD setup as a script does"), RuntimeHashSet->AddHLODSetup(MainPartitionName, FName("HLOD_Custom")));

	// A script can take the name the details panel gives its next new setup, HLOD_<index of the element appended after the others>
	const FName ScriptSetupName(*FString::Printf(TEXT("HLOD_%d"), GetRuntimePartitions(RuntimeHashSet)[0].HLODSetups.Num() + 1));
	TestTrue(TEXT("Add an HLOD setup named like the details panel's next one"), RuntimeHashSet->AddHLODSetup(MainPartitionName, ScriptSetupName));

	TSharedRef<IPropertyRowGenerator> RowGenerator = MakeRowGenerator(RuntimeHashSet);
	TSharedPtr<IPropertyHandle> RuntimePartitionHandle = GetFirstRuntimePartitionHandle(RowGenerator);
	TSharedPtr<IPropertyHandle> HLODSetupsHandle = RuntimePartitionHandle.IsValid() ? RuntimePartitionHandle->GetChildHandle(GET_MEMBER_NAME_CHECKED(FRuntimePartitionDesc, HLODSetups), false) : nullptr;
	TSharedPtr<IPropertyHandleArray> HLODSetupsArrayHandle = HLODSetupsHandle.IsValid() ? HLODSetupsHandle->AsArray() : nullptr;
	if (!TestTrue(TEXT("HLOD setups array handle"), HLODSetupsArrayHandle.IsValid()))
	{
		return false;
	}
	TestTrue(TEXT("Add an HLOD setup as the details panel does"), HLODSetupsArrayHandle->AddItem() == FPropertyAccess::Success);

	TSet<FName> HLODSetupNames;
	for (const FRuntimePartitionHLODSetup& HLODSetup : GetRuntimePartitions(RuntimeHashSet)[0].HLODSetups)
	{
		TestFalse(FString::Printf(TEXT("HLOD setup name %s is used twice"), *HLODSetup.Name.ToString()), HLODSetupNames.Contains(HLODSetup.Name));
		HLODSetupNames.Add(HLODSetup.Name);
	}
	return true;
}

#undef TEST_NAME_ROOT

#endif
