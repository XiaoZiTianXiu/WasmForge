// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Engine/Engine.h"
#include "Engine/World.h"
#include "IMediaAssetsModule.h"
#include "MediaPlate.h"
#include "MediaPlateComponent.h"
#include "MediaPlayer.h"
#include "Misc/ScopeExit.h"
#include "Modules/ModuleManager.h"
#include "UObject/Package.h"

// Sequencer media tracks find the plate to play through from the object they are bound to, which can be the plate actor
// or its component; a track whose binding is not recognized plays nothing and reports no error.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMediaPlatePlayerFromObjectTest, "System.Media.MediaPlate.PlayerFromObject", EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FMediaPlatePlayerFromObjectTest::RunTest(const FString& Parameters)
{
	IMediaAssetsModule* MediaAssetsModule = FModuleManager::LoadModulePtr<IMediaAssetsModule>("MediaAssets");
	if (!MediaAssetsModule)
	{
		AddError(TEXT("The MediaAssets module is not loaded."));
		return false;
	}

	if (!GEngine)
	{
		AddError(TEXT("The engine is not initialized."));
		return false;
	}

	// The plate component creates its player when it is registered, so spawn a plate in a world.
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	FWorldContext& WorldContext = GEngine->CreateNewWorldContext(EWorldType::Game);
	WorldContext.SetCurrentWorld(World);
	ON_SCOPE_EXIT
	{
		GEngine->DestroyWorldContext(World);
		World->DestroyWorld(false);
	};

	AMediaPlate* MediaPlate = World->SpawnActor<AMediaPlate>();
	UMediaPlateComponent* MediaPlateComponent = MediaPlate ? MediaPlate->MediaPlateComponent.Get() : nullptr;
	if (!MediaPlateComponent || !MediaPlateComponent->GetMediaPlayer())
	{
		AddError(TEXT("Could not spawn a media plate with a media player."));
		return false;
	}

	for (UObject* BoundObject : { static_cast<UObject*>(MediaPlate), static_cast<UObject*>(MediaPlateComponent) })
	{
		UObject* PlayerProxy = nullptr;
		UMediaPlayer* MediaPlayer = MediaAssetsModule->GetPlayerFromObject(BoundObject, PlayerProxy);
		TestTrue(FString::Printf(TEXT("%s: the component is the player proxy"), *BoundObject->GetClass()->GetName()), PlayerProxy == MediaPlateComponent);
		TestTrue(FString::Printf(TEXT("%s: the player is the component's player"), *BoundObject->GetClass()->GetName()), MediaPlayer == MediaPlateComponent->GetMediaPlayer());
	}

	UObject* OtherProxy = nullptr;
	MediaAssetsModule->GetPlayerFromObject(NewObject<UMediaPlayer>(GetTransientPackage()), OtherProxy);
	TestNull(TEXT("Other objects have no media plate proxy"), OtherProxy);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
