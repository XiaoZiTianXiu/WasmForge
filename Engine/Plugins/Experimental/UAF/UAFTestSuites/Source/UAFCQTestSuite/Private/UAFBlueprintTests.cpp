// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS
#if WITH_EDITOR

#include "UAFTestsUtilities.h"
#include "AnimNextTest.h"
#include "CQTest.h"
#include "Editor.h"
#include "Component/AnimNextComponent.h"
#include "Components/ActorComponent.h"
#include "Factories/BlueprintFactory.h"
#include "GameFramework/Character.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "Module/AnimNextModule.h"
#include "Module/AnimNextModuleFactory.h"
#include "Module/UAFSystemAssetData.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SCS_Node.h"
#include "Engine/SimpleConstructionScript.h"
#include "Engine/SkeletalMesh.h"
#include "ScopedTransaction.h"

TEST_CLASS(FAssetBlueprintTests, "Animation.UAF.Functional")
{
	UBlueprint* Blueprint = nullptr;
	UObject* UAFAsset = nullptr;
	UUAFComponent* AnimNextComponent = nullptr;
	UAssetEditorSubsystem* AssetEditorSubsystem = nullptr;

	BEFORE_EACH()
	{
		AssetEditorSubsystem = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>();
		ASSERT_THAT(IsNotNull(AssetEditorSubsystem));
	}

	AFTER_EACH()
	{
		// The factories create standalone assets, so garbage collection alone never frees them. They are marked as garbage
		// rather than deleted: the Blueprint's UAF component template references the System, so a reference-checked delete
		// of the System would fail.
		for (UObject* Asset : TArray<UObject*>{ Blueprint, UAFAsset })
		{
			if (Asset != nullptr)
			{
				AssetEditorSubsystem->CloseAllEditorsForAsset(Asset);
				Asset->ClearFlags(RF_Public | RF_Standalone);
				Asset->MarkAsGarbage();
			}
		}
		Blueprint = nullptr;
		UAFAsset = nullptr;
		AnimNextComponent = nullptr;

		// Also resets the undo buffer, which would otherwise keep this test's transactions for the next test
		UE::UAF::Tests::FUtils::CleanupAfterTests();
	}

	// QMetry Test Case:  UE-TC-10710 
	TEST_METHOD(Verify_Blueprint_Add_AnimNext_Component)
	{
		TestCommandBuilder
			.Do(TEXT("Create Character Blueprint Asset"), [&]()
			{
				UBlueprintFactory* Factory = NewObject<UBlueprintFactory>();
				Factory->ParentClass = ACharacter::StaticClass();
				
				const FString BlueprintName = "NewBlueprint";
				UObject* factoryObject = UAFTestsUtilities::CreateFactoryObject(Factory, UBlueprint::StaticClass(), BlueprintName);
				Blueprint = CastChecked<UBlueprint>(factoryObject);
				ASSERT_THAT(IsNotNull(Blueprint));
				ASSERT_THAT(AreEqual(BlueprintName, Blueprint->GetFName()));
			})
			.Then(TEXT("Create AnimNext Component"), [&]()
			{
				const FName ComponentName = FName(TEXT("AnimNext"));
				AnimNextComponent = NewObject<UUAFComponent>(GetTransientPackage(), UUAFComponent::StaticClass(), ComponentName);
				ASSERT_THAT(IsNotNull(AnimNextComponent));
				ASSERT_THAT(AreEqual(ComponentName, AnimNextComponent->GetFName()));
			})
			.Then(TEXT("Add the AnimNext Component to the Character Blueprint and Open in Editor"), [&]()
			{
				TArray<UActorComponent*> Components;
				Components.Add(AnimNextComponent);
				FKismetEditorUtilities::AddComponentsToBlueprint(Blueprint, Components);
				ASSERT_THAT(IsTrue(AssetEditorSubsystem->OpenEditorForAsset(Blueprint)));
			});
	}
	
	// QMetry Test Case:  UE-TC-10711
	TEST_METHOD(Verify_Assign_Module_To_Blueprint)
	{
		TestCommandBuilder
			.Do(TEXT("Create UAF Module Asset"), [&]()
			{
				const FString UAFModuleName = "NewAnimNextModule";
				const TSubclassOf<UUAFSystemFactory> ModuleFactoryClass = UUAFSystemFactory::StaticClass();
				UObject* factoryObject = UAFTestsUtilities::CreateFactoryObject(NewObject<UUAFSystemFactory>(), UUAFSystem::StaticClass(), UAFModuleName);				
				UAFAsset = CastChecked<UUAFSystem>(factoryObject);			
				ASSERT_THAT(IsNotNull(UAFAsset));
				ASSERT_THAT(AreEqual(UAFModuleName, UAFAsset->GetFName()));
			})			
			.Then(TEXT("Create Character Blueprint Asset"), [&]()
			{
				UBlueprintFactory* Factory = NewObject<UBlueprintFactory>();
				Factory->ParentClass = ACharacter::StaticClass();
				
				const FString BlueprintName = "NewBlueprint";
				UObject* factoryObject = UAFTestsUtilities::CreateFactoryObject(Factory, UBlueprint::StaticClass(), BlueprintName);
				Blueprint = CastChecked<UBlueprint>(factoryObject);
				ASSERT_THAT(IsNotNull(Blueprint));
				ASSERT_THAT(AreEqual(BlueprintName, Blueprint->GetFName()));
			})	
			.Then(TEXT("Create AnimNext Component"), [&]()
			{
				const FName ComponentName = FName(TEXT("AnimNext"));
				AnimNextComponent = NewObject<UUAFComponent>(UAFAsset->GetPackage(), UUAFComponent::StaticClass(), ComponentName);
				ASSERT_THAT(IsNotNull(AnimNextComponent));
				ASSERT_THAT(AreEqual(ComponentName, AnimNextComponent->GetFName()));
			})
			.Then(TEXT("Set the UAF Module and add the AnimNext Component to the Character Blueprint and Open in Editor"), [&]()
			{
				TArray<UActorComponent*> Components;
				AnimNextComponent->SetAssetInternal(FUAFSystemFactoryAsset_System(Cast<UUAFSystem>(UAFAsset)));
				Components.Add(AnimNextComponent);
				FKismetEditorUtilities::AddComponentsToBlueprint(Blueprint, Components);
				ASSERT_THAT(IsTrue(AssetEditorSubsystem->OpenEditorForAsset(Blueprint)));
			});
	}

	// QMetry Test Case:  UE-TC-19275
	TEST_METHOD(Verify_Swap_SkeletalMesh_With_UAF_Component_And_Undo)
	{
		TestCommandBuilder
			.Do(TEXT("Create a Character Blueprint with a UAF component running a System"), [this]()
			{
				UAFAsset = UAFTestsUtilities::CreateFactoryObject(NewObject<UUAFSystemFactory>(), UUAFSystem::StaticClass(), TEXT("SYS_MeshSwap"));
				ASSERT_THAT(IsNotNull(UAFAsset));

				UBlueprintFactory* Factory = NewObject<UBlueprintFactory>();
				Factory->ParentClass = ACharacter::StaticClass();
				Blueprint = Cast<UBlueprint>(UAFTestsUtilities::CreateFactoryObject(Factory, UBlueprint::StaticClass(), TEXT("BP_MeshSwap")));
				ASSERT_THAT(IsNotNull(Blueprint));

				AnimNextComponent = NewObject<UUAFComponent>(UAFAsset->GetPackage(), UUAFComponent::StaticClass(), TEXT("AnimNext"));
				ASSERT_THAT(IsNotNull(AnimNextComponent));
				AnimNextComponent->SetAssetInternal(FUAFSystemFactoryAsset_System(Cast<UUAFSystem>(UAFAsset)));
				TArray<UActorComponent*> Components;
				Components.Add(AnimNextComponent);
				FKismetEditorUtilities::AddComponentsToBlueprint(Blueprint, Components);
				FKismetEditorUtilities::CompileBlueprint(Blueprint);
				ASSERT_THAT(IsTrue(AssetEditorSubsystem->OpenEditorForAsset(Blueprint)));
			})
			.Then(TEXT("Swap the Mesh component's skeletal mesh, then undo"), [this]()
			{
				USkeletalMesh* OriginalMesh = LoadObject<USkeletalMesh>(nullptr, TEXT("/Engine/EngineMeshes/SkeletalCube.SkeletalCube"));
				const TCHAR* SwappedMeshPath = TEXT("/Engine/Tutorial/SubEditors/TutorialAssets/Character/TutorialTPP.TutorialTPP");
				USkeletalMesh* SwappedMesh = LoadObject<USkeletalMesh>(nullptr, SwappedMeshPath);
				ASSERT_THAT(IsNotNull(OriginalMesh));
				ASSERT_THAT(IsNotNull(SwappedMesh));

				// ACharacter's Mesh is a native component, so the Blueprint edits it on the generated class's CDO
				ACharacter* CharacterDefaults = Blueprint->GeneratedClass ? Blueprint->GeneratedClass->GetDefaultObject<ACharacter>() : nullptr;
				// Explicit guards rather than ASSERT_THAT(IsNotNull(...)): static analysis can't see that the assertion's early return covers the null case
				if (CharacterDefaults == nullptr)
				{
					ASSERT_FAIL(TEXT("The Blueprint's generated class has an ACharacter default object"));
				}
				USkeletalMeshComponent* MeshComponent = CharacterDefaults->GetMesh();
				if (MeshComponent == nullptr)
				{
					ASSERT_FAIL(TEXT("The ACharacter default object has a Mesh component"));
				}
				MeshComponent->SetSkeletalMeshAsset(OriginalMesh);

				{
					FScopedTransaction Transaction(NSLOCTEXT("UAFBlueprintTests", "SwapMesh", "Swap skeletal mesh"));
					MeshComponent->Modify();
					MeshComponent->SetSkeletalMeshAsset(SwappedMesh);
				}
				ASSERT_THAT(IsTrue(MeshComponent->GetSkeletalMeshAsset() == SwappedMesh, TEXT("The mesh swap applies")));

				ASSERT_THAT(IsTrue(GEditor->UndoTransaction()));
				ASSERT_THAT(IsTrue(MeshComponent->GetSkeletalMeshAsset() == OriginalMesh, TEXT("Undo restores the original skeletal mesh")));
			})
			.Then(TEXT("The Blueprint still compiles and keeps its UAF component"), [this]()
			{
				// Compiling regenerates the CDO, so this runs after the swap/undo checks that hold its Mesh component
				FKismetEditorUtilities::CompileBlueprint(Blueprint);
				ASSERT_THAT(IsFalse(Blueprint->Status == BS_Error));

				ASSERT_THAT(IsNotNull(Blueprint->SimpleConstructionScript));
				const bool bHasUAFComponent = Blueprint->SimpleConstructionScript->GetAllNodes().ContainsByPredicate([](const USCS_Node* InNode)
				{
					return InNode && InNode->ComponentClass && InNode->ComponentClass->IsChildOf(UUAFComponent::StaticClass());
				});
				ASSERT_THAT(IsTrue(bHasUAFComponent, TEXT("The UAF component survives the swap and the undo")));
			});
	}
};

#endif // WITH_EDITOR
#endif // WITH_DEV_AUTOMATION_TESTS
