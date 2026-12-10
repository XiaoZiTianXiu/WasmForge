// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Algo/Count.h"
#include "Dom/JsonObject.h"
#include "Editor.h"
#include "Engine/Brush.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Graph/MovieGraphConfig.h"
#include "Graph/MovieGraphQuickRenderSettings.h"
#include "Graph/MovieGraphRenderLayerSubsystem.h"
#include "Graph/Nodes/MovieGraphApplyViewportLookNode.h"
#include "Graph/Nodes/MovieGraphCollectionNode.h"
#include "Graph/Nodes/MovieGraphModifierNode.h"
#include "LevelSequence.h"
#include "UnrealCanvasRenderCommon.h"
#include "Misc/AutomationTest.h"
#include "MovieScene.h"
#include "Sections/MovieSceneSubSection.h"
#include "Tracks/MovieSceneCinematicShotTrack.h"
#include "UObject/StrongObjectPtr.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	TSharedPtr<FJsonObject> MakeLookParams(const TFunctionRef<void(FJsonObject&)> InFillFlags)
	{
		TSharedPtr<FJsonObject> Flags = MakeShared<FJsonObject>();
		InFillFlags(*Flags);
		TSharedPtr<FJsonObject> Params = MakeShared<FJsonObject>();
		Params->SetObjectField(TEXT("ViewportLookFlags"), Flags);
		return Params;
	}

	template<typename TNode>
	int32 CountNodes(const UMovieGraphConfig& InConfig)
	{
		return static_cast<int32>(Algo::CountIf(InConfig.GetNodes(), [](const TObjectPtr<UMovieGraphNode>& Node)
		{
			return Node && Node->IsA<TNode>();
		}));
	}
}

/** Which viewport-look flags a render's Params ask for, and the Quick Render bits the still path hands over. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUnrealCanvasRenderViewportLookFlagsTest,
	"UnrealCanvas.Render.ViewportLook.Flags",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasRenderViewportLookFlagsTest::RunTest(const FString& Parameters)
{
	using namespace UE::UnrealCanvasBridge::Render;

	FUnrealCanvasViewportLook Absent;
	FString Error;
	TestTrue(TEXT("no Params asks for nothing"), ResolveViewportLook(nullptr, Absent, Error) && !Absent.Any());

	FUnrealCanvasViewportLook Some;
	const TSharedPtr<FJsonObject> Params = MakeLookParams([](FJsonObject& Flags)
	{
		Flags.SetBoolField(TEXT("visibility"), true);
		Flags.SetBoolField(TEXT("showFlags"), false);
		Flags.SetObjectField(TEXT("viewMode"), MakeShared<FJsonObject>());
	});
	TestTrue(TEXT("flags resolve"), ResolveViewportLook(Params, Some, Error));
	TestTrue(TEXT("a true flag is read"), Some.bVisibility);
	TestFalse(TEXT("a false flag is read"), Some.bShowFlags);
	TestFalse(TEXT("a flag that cannot be read as a boolean is ignored"), Some.bViewMode);

	FUnrealCanvasViewportLook All;
	All.bVisibility = true;
	All.bShowFlags = true;
	All.bViewMode = true;
	const EMovieGraphQuickRenderViewportLookFlags Expected = EMovieGraphQuickRenderViewportLookFlags::Visibility
		| EMovieGraphQuickRenderViewportLookFlags::ShowFlags | EMovieGraphQuickRenderViewportLookFlags::ViewMode;
	TestEqual(TEXT("every flag maps to its Quick Render bit"), ToQuickRenderViewportLookFlags(All), static_cast<int32>(Expected));
	TestEqual(TEXT("no flag maps to none"), ToQuickRenderViewportLookFlags(FUnrealCanvasViewportLook()), 0);
	return true;
}

/** What a sequence render's viewport look puts on the graph's Globals branch, as Quick Render does for a still. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUnrealCanvasRenderViewportLookGraphTest,
	"UnrealCanvas.Render.ViewportLook.Graph",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasRenderViewportLookGraphTest::RunTest(const FString& Parameters)
{
	using namespace UE::UnrealCanvasBridge::Render;

	TStrongObjectPtr<UMovieGraphConfig> Config(NewObject<UMovieGraphConfig>(GetTransientPackage()));
	FString Error;

	TestTrue(TEXT("nothing requested changes nothing"), ApplyViewportLookToConfig(Config.Get(), FUnrealCanvasViewportLook(), Error)
		&& CountNodes<UMovieGraphApplyViewportLookNode>(*Config) == 0);

	FUnrealCanvasViewportLook Look;
	Look.bShowFlags = true;
	Look.bViewMode = true;
	TestTrue(TEXT("show flags and view mode apply"), ApplyViewportLookToConfig(Config.Get(), Look, Error));
	const UMovieGraphApplyViewportLookNode* LookNode = Cast<UMovieGraphApplyViewportLookNode>(
		Config->GetNodeForBranch(UMovieGraphApplyViewportLookNode::StaticClass(), UMovieGraphNode::GlobalsPinName));
	if (TestNotNull(TEXT("an Apply Viewport Look node is on Globals"), LookNode))
	{
		TestTrue(TEXT("it applies show flags and view mode, and not visibility"),
			LookNode->bOverride_bShowFlags && LookNode->bShowFlags
			&& LookNode->bOverride_bViewMode && LookNode->bViewMode
			&& !LookNode->bOverride_bVisibility);
	}
	TestEqual(TEXT("no visibility asked, so no collections"), CountNodes<UMovieGraphCollectionNode>(*Config), 0);

	Look.bVisibility = true;
	TestTrue(TEXT("visibility applies"), ApplyViewportLookToConfig(Config.Get(), Look, Error));
	TestEqual(TEXT("the Globals node is reused, not doubled"), CountNodes<UMovieGraphApplyViewportLookNode>(*Config), 1);
	TestEqual(TEXT("visible and hidden actors each get a collection"), CountNodes<UMovieGraphCollectionNode>(*Config), 2);
	TestEqual(TEXT("and a modifier"), CountNodes<UMovieGraphModifierNode>(*Config), 2);

	// Every actor but the builder brush lands in exactly one of the two collections.
	int32 Matched = 0;
	for (const TObjectPtr<UMovieGraphNode>& Node : Config->GetNodes())
	{
		const UMovieGraphCollectionNode* CollectionNode = Cast<UMovieGraphCollectionNode>(Node);
		if (CollectionNode && CollectionNode->Collection)
		{
			for (const UMovieGraphConditionGroup* Group : CollectionNode->Collection->GetConditionGroups())
			{
				for (const UMovieGraphConditionGroupQueryBase* Query : Group->GetQueries())
				{
					if (const UMovieGraphConditionGroupQuery_Actor* ActorQuery = Cast<UMovieGraphConditionGroupQuery_Actor>(Query))
					{
						Matched += ActorQuery->ActorsAndComponentsToMatch.Num();
					}
				}
			}
		}
	}
	int32 Expected = 0;
	if (UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr)
	{
		for (FActorIterator It(World); It; ++It)
		{
			if (*It && It->GetClass() != ABrush::StaticClass())
			{
				++Expected;
			}
		}
	}
	TestEqual(TEXT("every actor but the builder brush is matched once"), Matched, Expected);
	return true;
}

/**
 * Sequencer focus: the root-space range of the shots inside a focused shot section, from MRG's own shot list.
 * A root sequence of three 12-frame shots back to back; focusing the second renders frames 12 to 24.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUnrealCanvasRenderSequencerFocusTest,
	"UnrealCanvas.Render.SequencerFocus",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasRenderSequencerFocusTest::RunTest(const FString& Parameters)
{
	using namespace UE::UnrealCanvasBridge::Render;

	TStrongObjectPtr<ULevelSequence> RootSequence(NewObject<ULevelSequence>(GetTransientPackage(), TEXT("UnrealCanvasFocusTestRoot")));
	RootSequence->Initialize();
	UMovieScene* RootScene = RootSequence->GetMovieScene();
	RootScene->SetDisplayRate(FFrameRate(24, 1));
	const FFrameRate TickResolution = RootScene->GetTickResolution();
	const auto Ticks = [&TickResolution](const int32 InFrames)
	{
		return FFrameRate::TransformTime(FFrameTime(FFrameNumber(InFrames)), FFrameRate(24, 1), TickResolution).FloorToFrame();
	};
	RootScene->SetPlaybackRange(TRange<FFrameNumber>(Ticks(0), Ticks(36)));

	UMovieSceneCinematicShotTrack* ShotTrack = RootScene->AddTrack<UMovieSceneCinematicShotTrack>();
	TArray<UMovieSceneSubSection*> Sections;
	TArray<TStrongObjectPtr<ULevelSequence>> Shots;
	for (int32 Index = 0; Index < 3; ++Index)
	{
		ULevelSequence* Shot = NewObject<ULevelSequence>(GetTransientPackage(), *FString::Printf(TEXT("UnrealCanvasFocusTestShot%d"), Index));
		Shot->Initialize();
		Shot->GetMovieScene()->SetDisplayRate(FFrameRate(24, 1));
		Shot->GetMovieScene()->SetPlaybackRange(TRange<FFrameNumber>(Ticks(0), Ticks(12)));
		Shots.Emplace(Shot);
		Sections.Add(ShotTrack->AddSequence(Shot, Ticks(Index * 12), Ticks(12).Value));
	}

	TRange<FFrameNumber> Range;
	if (TestTrue(TEXT("the focused shot has a range"), ComputeFocusedRootRange(RootSequence.Get(), Sections[1], Range)))
	{
		TestEqual(TEXT("it starts where the shot does"), Range.GetLowerBoundValue().Value, Ticks(12).Value);
		TestEqual(TEXT("and ends where it does"), Range.GetUpperBoundValue().Value, Ticks(24).Value);
	}
	TestFalse(TEXT("no focus has no range"), ComputeFocusedRootRange(RootSequence.Get(), nullptr, Range));
	TestFalse(TEXT("a shot is never inside a null focus"), ShotIsInsideSubSection(nullptr, nullptr));
	TestEqual(TEXT("the focused sequence is named for the error and label"), FocusedSequenceName(Sections[1]), Shots[1]->GetName());
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
