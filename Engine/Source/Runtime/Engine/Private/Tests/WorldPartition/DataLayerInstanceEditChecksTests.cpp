// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_EDITOR
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Misc/ScopeExit.h"
#include "UObject/Package.h"
#include "WorldPartition/DataLayer/DataLayerAsset.h"
#include "WorldPartition/DataLayer/DataLayerInstanceWithAsset.h"
#include "WorldPartition/DataLayer/WorldDataLayers.h"
#endif

#if WITH_DEV_AUTOMATION_TESTS

#define TEST_NAME_ROOT "System.Engine.WorldPartition"

namespace WorldPartitionTests
{
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDataLayerInstanceRemoveActorChecksTest, TEST_NAME_ROOT ".DataLayerInstance.RemoveActorChecks", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FDataLayerInstanceRemoveActorChecksTest::RunTest(const FString& Parameters)
	{
#if WITH_EDITOR
		UWorld* World = UWorld::CreateWorld(EWorldType::Inactive, /*bInformEngineOfWorld=*/false, TEXT("DataLayerRemoveActorChecksWorld"));
		if (!TestNotNull(TEXT("Expected a world"), World))
		{
			return false;
		}
		ON_SCOPE_EXIT { World->DestroyWorld(/*bInformEngineOfWorld=*/false); };

		AWorldDataLayers* WorldDataLayers = AWorldDataLayers::Create(World);
		if (!TestNotNull(TEXT("Expected a WorldDataLayers actor"), WorldDataLayers))
		{
			return false;
		}

		UDataLayerAsset* Asset = NewObject<UDataLayerAsset>(GetTransientPackage());
		Asset->SetType(EDataLayerType::Runtime);
		UDataLayerInstanceWithAsset* Instance = NewObject<UDataLayerInstanceWithAsset>(WorldDataLayers, UDataLayerInstanceWithAsset::MakeName(Asset));
		if (!TestNotNull(TEXT("Expected a data layer instance"), Instance))
		{
			return false;
		}
		Instance->OnCreated(Asset);

		AActor* Actor = World->SpawnActor<AActor>();
		if (!TestNotNull(TEXT("Expected an actor"), Actor))
		{
			return false;
		}

		// A WorldDataLayers that isn't registered with its world can't be edited
		FText Reason;
		TestNull(TEXT("Expected the WorldDataLayers not to be registered with the world"), World->GetWorldDataLayers());
		TestTrue(TEXT("A data layer instance without registered WorldDataLayers is read-only"), Instance->IsReadOnly(&Reason));
		TestTrue(TEXT("The reason is the read-only state"), Reason.ToString().Contains(TEXT("not allowed")));

		// The actor isn't assigned to the data layer, so the removal is refused for that reason while editing is allowed
		World->SetWorldDataLayers(WorldDataLayers);
		WorldDataLayers->SetAllowRuntimeDataLayerEditing(true);
		Reason = FText::GetEmpty();
		TestFalse(TEXT("An unassigned actor can't be removed"), Instance->CanRemoveActor(Actor, &Reason));
		TestTrue(TEXT("The reason is the missing assignment"), Reason.ToString().Contains(TEXT("not assigned")));

		// A read-only data layer refuses the removal first, like CanAddActor does
		WorldDataLayers->SetAllowRuntimeDataLayerEditing(false);
		Reason = FText::GetEmpty();
		TestFalse(TEXT("A read-only data layer can't remove actors"), Instance->CanRemoveActor(Actor, &Reason));
		TestTrue(TEXT("The reason is the read-only state"), Reason.ToString().Contains(TEXT("not allowed")));
#endif
		return true;
	}
}

#undef TEST_NAME_ROOT

#endif // WITH_DEV_AUTOMATION_TESTS
