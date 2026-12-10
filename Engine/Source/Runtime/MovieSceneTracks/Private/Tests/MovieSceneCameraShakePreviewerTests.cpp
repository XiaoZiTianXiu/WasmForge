// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MovieSceneCameraShakePreviewerTests.h"

#include "Engine/World.h"
#include "Misc/AutomationTest.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/GarbageCollection.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/WeakObjectPtrTemplates.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MovieSceneCameraShakePreviewerTests)

// FCameraShakePreviewer only exists in the editor.
#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS

#include "Evaluation/MovieSceneCameraShakePreviewer.h"

namespace UE::MovieScene::Test
{

/**
 * A previewed world, torn down the way UEditorEngine::EditorDestroyWorld does it: DestroyWorld
 * broadcasts FWorldDelegates::OnWorldCleanup and unroots the world, and the collection that
 * CheckForWorldGCLeaks verifies happens afterwards.
 */
struct FCameraShakePreviewerFixture
{
	UE_NONCOPYABLE(FCameraShakePreviewerFixture)

	FCameraShakePreviewerFixture()
	{
		const FName WorldName = MakeUniqueObjectName(GetTransientPackage(), UWorld::StaticClass(), TEXT("CameraShakePreviewerTestWorld"));
		World = UWorld::CreateWorld(EWorldType::Editor, /*bInformEngineOfWorld*/false, WorldName, GetTransientPackage());
		check(World);
	}

	~FCameraShakePreviewerFixture()
	{
		TearDownWorld();
	}

	UCameraShakeBase* AddEndlessShake(FCameraShakePreviewer& Previewer)
	{
		FCameraShakePreviewerAddParams Params;
		Params.ShakeClass = UTestEndlessCameraShake::StaticClass();
		Params.GlobalStartTime = 0.f;
		return Previewer.AddCameraShake(Params);
	}

	void TearDownWorld()
	{
		if (World)
		{
			World->DestroyWorld(/*bInformEngineOfWorld*/false);
			World = nullptr;
		}
	}

	UWorld* World = nullptr;
};

} // namespace UE::MovieScene::Test

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieSceneCameraShakePreviewerWorldCleanupTest,
		"System.Engine.Sequencer.CameraShakePreviewer.WorldCleanupReleasesShakes",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMovieSceneCameraShakePreviewerWorldCleanupTest::RunTest(const FString& Parameters)
{
	using namespace UE::MovieScene::Test;

	FCameraShakePreviewerFixture Fixture;
	FCameraShakePreviewer Previewer(Fixture.World);

	UCameraShakeBase* Shake = Fixture.AddEndlessShake(Previewer);
	if (!TestNotNull(TEXT("Endless shake was added to the previewer"), Shake))
	{
		return false;
	}
	TestEqual(TEXT("Previewer has one active shake"), Previewer.NumActiveCameraShakes(), 1);
	TestTrue(TEXT("Shake is outered to the previewed world"), Shake->GetOuter() == Fixture.World);
	TestFalse(TEXT("Endless shake never reports itself finished"), Shake->IsFinished());

	Fixture.TearDownWorld();

	TestEqual(TEXT("Previewer released its shakes on world cleanup"), Previewer.NumActiveCameraShakes(), 0);
	TestNull(TEXT("Previewer forgot the world it was previewing"), Previewer.GetWorld());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieSceneCameraShakePreviewerWorldLeakTest,
		"System.Engine.Sequencer.CameraShakePreviewer.WorldCleanupAllowsWorldCollection",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMovieSceneCameraShakePreviewerWorldLeakTest::RunTest(const FString& Parameters)
{
	using namespace UE::MovieScene::Test;

	TWeakObjectPtr<UWorld> WeakWorld;
	{
		FCameraShakePreviewerFixture Fixture;
		FCameraShakePreviewer Previewer(Fixture.World);
		WeakWorld = Fixture.World;

		if (!TestNotNull(TEXT("Endless shake was added to the previewer"), Fixture.AddEndlessShake(Previewer)))
		{
			return false;
		}

		Fixture.TearDownWorld();

		// The previewer is deliberately still alive, as it is while FEditorFileUtils::LoadMap collects.
		CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS, /*bPerformFullPurge*/true);

		TestNull(TEXT("Outgoing world was collected while the previewer was still alive"), WeakWorld.Get());
	}

	return true;
}

#endif // WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS
