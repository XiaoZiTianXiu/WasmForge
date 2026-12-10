// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_AUTOMATION_TESTS

#include "UnrealEdCopyPasteTestActor.h"

#include "Editor.h"
#include "Engine/Selection.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Tests/AutomationEditorCommon.h"

#define LOCTEXT_NAMESPACE "EditorCopyPasteCrossActorRefTests"

/**
 * When two actors are pasted together
 * and each references a sub-object owned by the other, both references must remap to the
 * pasted peers' sub-objects, regardless of TMap iteration order in UFactoryCreateText.
 *
 * Covers three flavors of sub-object in a single paste round-trip:
 *   - Default sub-object (TestComponent, created in the actor's constructor)
 *   - Instance sub-object (InstanceSubobject, created post-spawn via NewObject; the case
 *     that Pass 1a's ImportCreateObjectsStep is specifically responsible for adding to
 *     the shared ExistingToNewMap)
 *   - Nested instance sub-object (InstanceSubobject->NestedSubobject, outer'd to another
 *     instance sub-object rather than the actor; verifies Pass 1a recurses into nested
 *     Begin Object blocks and registers every level in the shared map)
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCopyPasteCrossActorSubObjectRefTest, "System.Editor.UnrealEd.CopyPaste.CrossActorSubObjectRef", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCopyPasteCrossActorSubObjectRefTest::RunTest(const FString& Parameters)
{
	UWorld* World = FAutomationEditorCommonUtils::CreateNewMap();
	if (!TestNotNull(TEXT("CreateNewMap returned a world"), World))
	{
		return false;
	}

	AUnrealEdCopyPasteTestActor* ActorA = World->SpawnActor<AUnrealEdCopyPasteTestActor>();
	AUnrealEdCopyPasteTestActor* ActorB = World->SpawnActor<AUnrealEdCopyPasteTestActor>();
	if (!TestNotNull(TEXT("Spawned ActorA"), ActorA))
	{
		return false;
	}
	if (!TestNotNull(TEXT("Spawned ActorB"), ActorB))
	{
		return false;
	}

	ActorA->TestTag = TEXT("A");
	ActorB->TestTag = TEXT("B");

	// Default sub-object cross-refs (TestComponent created in constructor as the RootComponent).
	ActorA->ExternalRef = ActorB->TestComponent;
	ActorB->ExternalRef = ActorA->TestComponent;

	// Instance sub-object cross-refs (created post-spawn, not via the constructor).
	ActorA->InstanceSubobject = NewObject<UUnrealEdCopyPasteTestSubobject>(ActorA, TEXT("InstanceSubobjectA"));
	ActorB->InstanceSubobject = NewObject<UUnrealEdCopyPasteTestSubobject>(ActorB, TEXT("InstanceSubobjectB"));
	ActorA->ExternalInstanceRef = ActorB->InstanceSubobject;
	ActorB->ExternalInstanceRef = ActorA->InstanceSubobject;

	// Nested sub-object cross-refs (outer'd to InstanceSubobject, not the actor).
	ActorA->InstanceSubobject->NestedSubobject = NewObject<UUnrealEdCopyPasteTestSubobject>(ActorA->InstanceSubobject, TEXT("NestedSubobjectA"));
	ActorB->InstanceSubobject->NestedSubobject = NewObject<UUnrealEdCopyPasteTestSubobject>(ActorB->InstanceSubobject, TEXT("NestedSubobjectB"));
	ActorA->ExternalNestedRef = ActorB->InstanceSubobject->NestedSubobject;
	ActorB->ExternalNestedRef = ActorA->InstanceSubobject->NestedSubobject;

	GEditor->SelectNone(/*bNoteSelectionChange=*/false, /*bDeselectBSPSurfs=*/true, /*WarnAboutManyActors=*/false);
	GEditor->SelectActor(ActorA, /*bInSelected=*/true, /*bNotify=*/false, /*bSelectEvenIfHidden=*/true);
	GEditor->SelectActor(ActorB, /*bInSelected=*/true, /*bNotify=*/false, /*bSelectEvenIfHidden=*/true);

	FString T3DText;
	GEditor->CopySelectedActorsToClipboard(World, /*bShouldCut=*/false, /*bIsMove=*/false, /*bWarnAboutReferences=*/false, &T3DText);
	if (!TestTrue(TEXT("Copied T3D is non-empty"), !T3DText.IsEmpty()))
	{
		return false;
	}

	GEditor->edactPasteSelected(World, /*bDuplicate=*/false, /*bOffsetLocations=*/false, /*bWarnIfHidden=*/false, &T3DText);

	AUnrealEdCopyPasteTestActor* PastedA = nullptr;
	AUnrealEdCopyPasteTestActor* PastedB = nullptr;
	for (TActorIterator<AUnrealEdCopyPasteTestActor> It(World); It; ++It)
	{
		AUnrealEdCopyPasteTestActor* Candidate = *It;
		if (Candidate == ActorA || Candidate == ActorB)
		{
			continue;
		}
		if (Candidate->TestTag == TEXT("A"))
		{
			PastedA = Candidate;
		}
		else if (Candidate->TestTag == TEXT("B"))
		{
			PastedB = Candidate;
		}
	}

	UTEST_NOT_NULL(TEXT("Pasted A located by TestTag"), PastedA);
	UTEST_NOT_NULL(TEXT("Pasted B located by TestTag"), PastedB);
	UTEST_NOT_NULL(TEXT("Pasted A has a default TestComponent sub-object"), PastedA->TestComponent.Get());
	UTEST_NOT_NULL(TEXT("Pasted B has a default TestComponent sub-object"), PastedB->TestComponent.Get());
	UTEST_NOT_NULL(TEXT("Pasted A has an InstanceSubobject"), PastedA->InstanceSubobject.Get());
	UTEST_NOT_NULL(TEXT("Pasted B has an InstanceSubobject"), PastedB->InstanceSubobject.Get());
	UTEST_NOT_NULL(TEXT("Pasted A has a NestedSubobject"), PastedA->InstanceSubobject->NestedSubobject.Get());
	UTEST_NOT_NULL(TEXT("Pasted B has a NestedSubobject"), PastedB->InstanceSubobject->NestedSubobject.Get());

	// Instance sub-objects must be deep-copied (distinct from originals, outer'd to the pasted actors).
	TestEqual(TEXT("Pasted A's InstanceSubobject is owned by pasted A"), PastedA->InstanceSubobject->GetOuter(), static_cast<UObject*>(PastedA));
	TestEqual(TEXT("Pasted B's InstanceSubobject is owned by pasted B"), PastedB->InstanceSubobject->GetOuter(), static_cast<UObject*>(PastedB));
	TestNotEqual(TEXT("Pasted A's InstanceSubobject is not the original"), PastedA->InstanceSubobject.Get(), ActorA->InstanceSubobject.Get());
	TestNotEqual(TEXT("Pasted B's InstanceSubobject is not the original"), PastedB->InstanceSubobject.Get(), ActorB->InstanceSubobject.Get());

	// Nested sub-objects must be deep-copied AND outer'd to the pasted InstanceSubobject (not the original or the actor).
	TestEqual(TEXT("Pasted A's NestedSubobject is outer'd to pasted A's InstanceSubobject"), PastedA->InstanceSubobject->NestedSubobject->GetOuter(), static_cast<UObject*>(PastedA->InstanceSubobject.Get()));
	TestEqual(TEXT("Pasted B's NestedSubobject is outer'd to pasted B's InstanceSubobject"), PastedB->InstanceSubobject->NestedSubobject->GetOuter(), static_cast<UObject*>(PastedB->InstanceSubobject.Get()));
	TestNotEqual(TEXT("Pasted A's NestedSubobject is not the original"), PastedA->InstanceSubobject->NestedSubobject.Get(), ActorA->InstanceSubobject->NestedSubobject.Get());
	TestNotEqual(TEXT("Pasted B's NestedSubobject is not the original"), PastedB->InstanceSubobject->NestedSubobject.Get(), ActorB->InstanceSubobject->NestedSubobject.Get());

	// Cross-actor refs to default sub-objects resolve symmetrically to the pasted peers.
	TestEqual(TEXT("Pasted A.ExternalRef points at pasted B's TestComponent"), PastedA->ExternalRef.Get(), PastedB->TestComponent.Get());
	TestEqual(TEXT("Pasted B.ExternalRef points at pasted A's TestComponent"), PastedB->ExternalRef.Get(), PastedA->TestComponent.Get());

	// Cross-actor refs to instance sub-objects resolve symmetrically to the pasted peers.
	TestEqual(TEXT("Pasted A.ExternalInstanceRef points at pasted B's InstanceSubobject"), PastedA->ExternalInstanceRef.Get(), PastedB->InstanceSubobject.Get());
	TestEqual(TEXT("Pasted B.ExternalInstanceRef points at pasted A's InstanceSubobject"), PastedB->ExternalInstanceRef.Get(), PastedA->InstanceSubobject.Get());

	// Cross-actor refs to nested sub-objects resolve symmetrically to the pasted peers' nested sub-objects.
	TestEqual(TEXT("Pasted A.ExternalNestedRef points at pasted B's NestedSubobject"), PastedA->ExternalNestedRef.Get(), PastedB->InstanceSubobject->NestedSubobject.Get());
	TestEqual(TEXT("Pasted B.ExternalNestedRef points at pasted A's NestedSubobject"), PastedB->ExternalNestedRef.Get(), PastedA->InstanceSubobject->NestedSubobject.Get());

	return true;
}

#undef LOCTEXT_NAMESPACE

#endif // WITH_AUTOMATION_TESTS
