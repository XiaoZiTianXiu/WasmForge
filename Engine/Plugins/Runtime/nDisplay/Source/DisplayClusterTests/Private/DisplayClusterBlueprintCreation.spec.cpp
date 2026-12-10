// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "DisplayClusterTestUtils.h"

#include "Blueprints/DisplayClusterBlueprint.h"
#include "Components/DisplayClusterScreenComponent.h"
#include "DisplayClusterConfigurationTypes.h"
#include "DisplayClusterRootActor.h"

#include "Algo/Count.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Engine/SCS_Node.h"
#include "Engine/SimpleConstructionScript.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Misc/PackageName.h"
#include "UObject/Package.h"

/**
 * Regression tests for UE-416701.
 *
 * Only UDisplayClusterConfiguratorFactory gave a new nDisplay Blueprint its config data, so one created any other way (for
 * example by BlueprintEditorLibrary.create_blueprint_asset_with_parent, which calls FKismetEditorUtilities::CreateBlueprint)
 * had no config until it was opened in the editor.
 */
namespace UE::DisplayCluster::BlueprintCreationTest
{
	const TCHAR* const GenericPackageName = TEXT("/Temp/DisplayClusterBlueprintCreation/GenericBlueprint");
	const TCHAR* const ChildPackageName = TEXT("/Temp/DisplayClusterBlueprintCreation/ChildBlueprint");
	const TCHAR* const ParentNodeId = TEXT("Node_Parent");

	int32 CountScreenNodes(const UBlueprint* Blueprint)
	{
		if (!Blueprint || !Blueprint->SimpleConstructionScript)
		{
			return 0;
		}

		return Algo::CountIf(Blueprint->SimpleConstructionScript->GetAllNodes(), [](const USCS_Node* Node)
		{
			return Node && Node->ComponentClass && Node->ComponentClass->IsChildOf(UDisplayClusterScreenComponent::StaticClass());
		});
	}
}

BEGIN_DEFINE_SPEC(FDisplayClusterBlueprintCreationSpec, "DisplayCluster.BlueprintCreation", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	/** Assets the test created, deleted after it in reverse order so children go before their parents. */
	TArray<UBlueprint*> CreatedAssets;

	/** Creates a Blueprint the way BlueprintEditorLibrary.create_blueprint_asset_with_parent does. */
	UBlueprint* CreateGenericBlueprint(UClass* ParentClass, const TCHAR* PackageName);

END_DEFINE_SPEC(FDisplayClusterBlueprintCreationSpec)

void FDisplayClusterBlueprintCreationSpec::Define()
{
	using namespace UE::DisplayCluster::BlueprintCreationTest;

	AfterEach([this]()
	{
		for (int32 Index = CreatedAssets.Num() - 1; Index >= 0; --Index)
		{
			if (IsValid(CreatedAssets[Index]))
			{
				FAssetRegistryModule::AssetDeleted(CreatedAssets[Index]);
				DisplayClusterTestUtils::CleanUpAssetAndPackage(CreatedAssets[Index]);
			}
		}

		CreatedAssets.Reset();
	});

	It("should give an nDisplay Blueprint created outside the factory the factory's config and screen", [this]()
	{
		UDisplayClusterBlueprint* Blueprint = Cast<UDisplayClusterBlueprint>(CreateGenericBlueprint(ADisplayClusterRootActor::StaticClass(), GenericPackageName));
		if (!TestNotNull(TEXT("The Blueprint is an nDisplay Blueprint"), Blueprint) || Blueprint == nullptr)
		{
			return;
		}

		UDisplayClusterConfigurationData* Config = Blueprint->GetOrLoadConfig();
		if (TestNotNull(TEXT("Config data right after creation"), Config) && Config != nullptr)
		{
			TestNotNull(TEXT("Cluster"), Config->Cluster.Get());
		}

		TestEqual(TEXT("Screen components"), CountScreenNodes(Blueprint), 1);

		FKismetEditorUtilities::CompileBlueprint(Blueprint);
		TestNotNull(TEXT("Config data after compiling"), Blueprint->GetOrLoadConfig());
	});

	It("should set up a Blueprint the factory creates once", [this]()
	{
		UDisplayClusterBlueprint* Blueprint = DisplayClusterTestUtils::CreateDisplayClusterAsset();
		if (!TestNotNull(TEXT("Factory Blueprint"), Blueprint) || Blueprint == nullptr)
		{
			return;
		}

		CreatedAssets.Add(Blueprint);
		TestNotNull(TEXT("Config data"), Blueprint->GetOrLoadConfig());
		TestEqual(TEXT("Screen components"), CountScreenNodes(Blueprint), 1);
	});

	It("should keep the config a child Blueprint inherits", [this]()
	{
		UDisplayClusterBlueprint* Parent = DisplayClusterTestUtils::CreateDisplayClusterAsset();
		if (!TestNotNull(TEXT("Parent Blueprint"), Parent) || Parent == nullptr)
		{
			return;
		}

		CreatedAssets.Add(Parent);
		UDisplayClusterConfigurationData* ParentConfig = Parent->GetOrLoadConfig();
		if (!TestNotNull(TEXT("Parent config"), ParentConfig) || ParentConfig == nullptr
			|| !TestNotNull(TEXT("Parent cluster node"), DisplayClusterTestUtils::AddClusterNodeToCluster(Parent, ParentConfig->Cluster, ParentNodeId, /*bCallPostEditChange*/ false)))
		{
			return;
		}

		FKismetEditorUtilities::CompileBlueprint(Parent);

		UDisplayClusterBlueprint* Child = Cast<UDisplayClusterBlueprint>(CreateGenericBlueprint(Parent->GeneratedClass, ChildPackageName));
		if (!TestNotNull(TEXT("Child is an nDisplay Blueprint"), Child) || Child == nullptr)
		{
			return;
		}

		UDisplayClusterConfigurationData* ChildConfig = Child->GetOrLoadConfig();
		if (TestNotNull(TEXT("Child config"), ChildConfig) && ChildConfig != nullptr)
		{
			TestNotNull(TEXT("Child keeps the parent's cluster node"), ChildConfig->GetNode(ParentNodeId));
		}

		TestEqual(TEXT("Screen components added to the child"), CountScreenNodes(Child), 0);
	});
}

UBlueprint* FDisplayClusterBlueprintCreationSpec::CreateGenericBlueprint(UClass* ParentClass, const TCHAR* PackageName)
{
	UPackage* Package = CreatePackage(PackageName);
	if (!TestNotNull(TEXT("Package"), Package) || Package == nullptr)
	{
		return nullptr;
	}

	UBlueprint* Blueprint = FKismetEditorUtilities::CreateBlueprint(ParentClass, Package, FPackageName::GetShortFName(PackageName), BPTYPE_Normal);
	if (TestNotNull(TEXT("Blueprint"), Blueprint) && Blueprint != nullptr)
	{
		// DisplayClusterTestUtils::CleanUpAssetAndPackage() expects both rooted, as CreateDisplayClusterAsset() leaves them.
		Blueprint->AddToRoot();
		Package->AddToRoot();
		FAssetRegistryModule::AssetCreated(Blueprint);
		CreatedAssets.Add(Blueprint);
	}

	return Blueprint;
}

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
