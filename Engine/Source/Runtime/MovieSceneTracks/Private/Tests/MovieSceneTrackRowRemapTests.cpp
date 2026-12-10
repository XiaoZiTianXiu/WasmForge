// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreTypes.h"
#include "Misc/AutomationTest.h"
#include "MovieSceneSection.h"
#include "Tracks/MovieSceneFloatTrack.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITORONLY_DATA

#define LOCTEXT_NAMESPACE "MovieSceneTrackRowRemapTests"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovieSceneTrackRowRemapTest,
		"System.Engine.Sequencer.Tracks.RowRemap",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMovieSceneTrackRowRemapTest::RunTest(const FString& Parameters)
{
	TStrongObjectPtr<UMovieSceneFloatTrack> Track(NewObject<UMovieSceneFloatTrack>(GetTransientPackage()));
	TArray<UMovieSceneSection*> Sections;
	for (int32 RowIndex = 0; RowIndex < 3; ++RowIndex)
	{
		UMovieSceneSection* Section = Track->CreateNewSection();
		Section->SetRowIndex(RowIndex);
		Track->AddSection(*Section);
		Sections.Add(Section);
	}

	// Row 0 stays unnamed so the names after it are positional, and row 3 holds metadata but no section.
	const FText SecondName = LOCTEXT("SecondRow", "Second");
	const FText ThirdName = LOCTEXT("ThirdRow", "Third");
	Track->SetTrackRowDisplayName(SecondName, 1);
	Track->SetTrackRowDisplayName(ThirdName, 2);
	Track->FindOrAddTrackRowMetadata(3);

	// Insert a new row at the top: every row moves down one and row 0 is new.
	for (UMovieSceneSection* Section : Sections)
	{
		Section->SetRowIndex(Section->GetRowIndex() + 1);
	}
	TMap<int32, int32> NewToOldRowIndices;
	NewToOldRowIndices.Add(0, INDEX_NONE);
	for (int32 NewIndex = 1; NewIndex <= 4; ++NewIndex)
	{
		NewToOldRowIndices.Add(NewIndex, NewIndex - 1);
	}
	Track->OnRowIndicesChanged(NewToOldRowIndices);

	UTEST_TRUE("The second row's name moves down past the unnamed row", Track->GetTrackRowDisplayName(2).EqualTo(SecondName));
	UTEST_TRUE("The third row's name moves down", Track->GetTrackRowDisplayName(3).EqualTo(ThirdName));
	UTEST_FALSE("The new row has no name", Track->GetTrackRowDisplayName(0).EqualTo(SecondName) || Track->GetTrackRowDisplayName(0).EqualTo(ThirdName));
	UTEST_FALSE("The unnamed row stays unnamed", Track->GetTrackRowDisplayName(1).EqualTo(SecondName));
	UTEST_NOT_NULL("Metadata on a row without sections moves down", Track->FindTrackRowMetadata(4));
	UTEST_NULL("Metadata leaves its old row", Track->FindTrackRowMetadata(3));

	return true;
}

#undef LOCTEXT_NAMESPACE

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_EDITORONLY_DATA
