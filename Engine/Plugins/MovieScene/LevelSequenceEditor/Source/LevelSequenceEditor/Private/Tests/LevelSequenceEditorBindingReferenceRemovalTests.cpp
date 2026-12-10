// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS

#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Editor.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Misc/AutomationTest.h"
#include "Misc/Guid.h"
#include "Misc/ScopeExit.h"
#include "MovieSceneBindingReferences.h"
#include "UniversalObjectLocator.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLevelSequenceEditorBindingReferenceRemovalTests,
	"AI.Sequencer.LevelSequenceEditorTools.BindingReferenceRemoval",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FLevelSequenceEditorBindingReferenceRemovalTests::RunTest(const FString& Parameters)
{
	UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
	if (!TestNotNull(TEXT("Editor world"), World))
	{
		return false;
	}

	AActor* First = World->SpawnActor<AActor>();
	AActor* Middle = World->SpawnActor<AActor>();
	AActor* Last = World->SpawnActor<AActor>();
	ON_SCOPE_EXIT
	{
		if (First)
		{
			World->DestroyActor(First);
		}
		if (Middle)
		{
			World->DestroyActor(Middle);
		}
		if (Last)
		{
			World->DestroyActor(Last);
		}
	};
	if (!TestNotNull(TEXT("First actor"), First) || !TestNotNull(TEXT("Middle actor"), Middle)
		|| !TestNotNull(TEXT("Last actor"), Last))
	{
		return false;
	}

	const FGuid BindingID = FGuid::NewGuid();
	FMovieSceneBindingReferences References;
	References.AddBinding(BindingID, FUniversalObjectLocator(First, World));
	References.AddBinding(BindingID, FUniversalObjectLocator(Middle, World));
	References.AddBinding(BindingID, FUniversalObjectLocator(Last, World));
	TestEqual(TEXT("Three references before removal"), References.GetReferences(BindingID).Num(), 3);

	const TArray<UObject*> ObjectsToRemove{ Middle };
	References.RemoveObjects(BindingID, ObjectsToRemove, World);
	const TArrayView<const FMovieSceneBindingReference> Remaining = References.GetReferences(BindingID);
	TestEqual(TEXT("Two references after removing middle actor"), Remaining.Num(), 2);
	if (Remaining.Num() == 2)
	{
		TestEqual(TEXT("First actor remains bound"), Remaining[0].Locator.SyncFind(World), static_cast<UObject*>(First));
		TestEqual(TEXT("Last actor remains bound"), Remaining[1].Locator.SyncFind(World), static_cast<UObject*>(Last));
	}

	FMovieSceneBindingReferences ReferencesWithMissingObjects;
	ReferencesWithMissingObjects.AddBinding(BindingID, FUniversalObjectLocator(First, World));
	ReferencesWithMissingObjects.AddBinding(BindingID, FUniversalObjectLocator());
	ReferencesWithMissingObjects.AddBinding(BindingID, FUniversalObjectLocator());
	ReferencesWithMissingObjects.AddBinding(BindingID, FUniversalObjectLocator(Last, World));
	ReferencesWithMissingObjects.RemoveInvalidObjects(BindingID, World);
	const TArrayView<const FMovieSceneBindingReference> ValidReferences = ReferencesWithMissingObjects.GetReferences(BindingID);
	TestEqual(TEXT("Consecutive invalid references are removed"), ValidReferences.Num(), 2);
	if (ValidReferences.Num() == 2)
	{
		TestEqual(TEXT("First valid actor remains bound"), ValidReferences[0].Locator.SyncFind(World), static_cast<UObject*>(First));
		TestEqual(TEXT("Last valid actor remains bound"), ValidReferences[1].Locator.SyncFind(World), static_cast<UObject*>(Last));
	}
	return true;
}

#endif
