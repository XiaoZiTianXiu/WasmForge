// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_AUTOMATION_TESTS

#include "UnrealEdCopyPasteTestActor.h"

#include "Components/SceneComponent.h"
#include "Editor.h"
#include "Engine/Selection.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Tests/AutomationEditorCommon.h"

#define LOCTEXT_NAMESPACE "EditorCopyPasteRegistrationOrderTests"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCopyPasteRegistrationOrderTest, "System.Editor.UnrealEd.CopyPaste.RegistrationOrder", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCopyPasteRegistrationOrderTest::RunTest(const FString& Parameters)
{
	UWorld* World = FAutomationEditorCommonUtils::CreateNewMap();
	UTEST_NOT_NULL(TEXT("CreateNewMap returned a world"), World);

	AUnrealEdCopyPasteTestActor* SourceActor = World->SpawnActor<AUnrealEdCopyPasteTestActor>();
	UTEST_NOT_NULL(TEXT("Spawned source actor"), SourceActor);
	SourceActor->TestTag = TEXT("RegistrationOrder");

	GEditor->SelectNone(/*bNoteSelectionChange=*/false, /*bDeselectBSPSurfs=*/true, /*WarnAboutManyActors=*/false);
	GEditor->SelectActor(SourceActor, /*bInSelected=*/true, /*bNotify=*/false, /*bSelectEvenIfHidden=*/true);

	FString T3DText;
	GEditor->CopySelectedActorsToClipboard(World, /*bShouldCut=*/false, /*bIsMove=*/false, /*bWarnAboutReferences=*/false, &T3DText);
	UTEST_TRUE(TEXT("Copied T3D is non-empty"), !T3DText.IsEmpty());

	GEditor->edactPasteSelected(World, /*bDuplicate=*/false, /*bOffsetLocations=*/false, /*bWarnIfHidden=*/false, &T3DText);

	AUnrealEdCopyPasteTestActor* PastedActor = nullptr;
	for (TActorIterator<AUnrealEdCopyPasteTestActor> It(World); It; ++It)
	{
		if (*It != SourceActor && It->TestTag == TEXT("RegistrationOrder"))
		{
			PastedActor = *It;
			break;
		}
	}
	UTEST_NOT_NULL(TEXT("Located pasted actor by TestTag"), PastedActor);
	UTEST_TRUE(TEXT("Pasted actor received at least one PostEditImport call"), PastedActor->PostEditImportCallCount > 0);
	UTEST_TRUE(TEXT("Pasted actor's PostRegisterAllComponents fired between PreEditChange and the final PostEditImport"), PastedActor->bPostRegisterFiredBeforeLastPostEditImport);
	UTEST_TRUE(TEXT("Pasted actor's RootComponent was registered at the final PostEditImport"), PastedActor->bRootComponentRegisteredAtLastPostEditImport);
	UTEST_NOT_NULL(TEXT("Pasted actor has a RootComponent"), PastedActor->GetRootComponent());
	UTEST_TRUE(TEXT("Pasted actor's RootComponent is currently registered"), PastedActor->GetRootComponent()->IsRegistered());

	return true;
}

#undef LOCTEXT_NAMESPACE

#endif // WITH_AUTOMATION_TESTS
