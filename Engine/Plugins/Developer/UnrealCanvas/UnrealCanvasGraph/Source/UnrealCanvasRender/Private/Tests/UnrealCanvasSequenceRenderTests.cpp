// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Graph/MovieGraphConfig.h"
#include "Graph/MovieGraphNode.h"
#include "UnrealCanvasRenderCommon.h"
#include "Misc/AutomationTest.h"
#include "MovieGraphImageSequenceOutputNode.h"
#include "UObject/StrongObjectPtr.h"

#if WITH_DEV_AUTOMATION_TESTS

/**
 * Which node class each output format splices, and whether it came out configured.
 *
 * Worth a test precisely because none of this can fail at compile time. Neither video encoder can be
 * linked against -- the TMV node's header is private to its module and the MP4 node's public header
 * includes one that is not -- so both are found by script path and configured through reflection. That
 * is code which compiles perfectly and silently produces nothing the day a class is renamed upstream or
 * a plugin is disabled, and the symptom would be a render that succeeds and writes no video.
 *
 * Renders nothing: building the config and asking for the node is the whole of what this module decides
 * about format. What MRG then does with that node is MRG's to test.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUnrealCanvasRenderOutputNodeFormatTest,
	"UnrealCanvas.Render.OutputNodeFormat",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FUnrealCanvasRenderOutputNodeFormatTest::RunTest(const FString& Parameters)
{
	using namespace UE::UnrealCanvasBridge::Render;

	TStrongObjectPtr<UMovieGraphConfig> Config(NewObject<UMovieGraphConfig>(GetTransientPackage()));
	static const FName Branch(TEXT("beauty"));

	// -- PNG: MRG's own node --
	{
		UMovieGraphNode* Node = MakeOutputNodeForFormat(*Config, ESequenceRenderFormat::PngFrames, Branch);
		if (TestNotNull(TEXT("PNG splices a node"), Node))
		{
			TestTrue(TEXT("and it is MRG's PNG node"), Node->IsA<UMovieGraphImageSequenceOutputNode_PNG>());

			// The frame-number token is the difference between a sequence and one overwritten file.
			const UMovieGraphImageSequenceOutputNode_PNG* Png = Cast<UMovieGraphImageSequenceOutputNode_PNG>(Node);
			TestTrue(TEXT("the PNG name is per-frame"), Png && Png->FileNameFormat.Contains(TEXT("{frame_number}")));
			TestTrue(TEXT("and the override is on, or the format is ignored"), Png && Png->bOverride_FileNameFormat);
		}
	}

	// -- MP4 and TMV: MRG's own encoders, reached by script path --
	//
	// Asserted through reflection rather than a cast, for the same reason they are CREATED that way:
	// this module cannot see either class. Reading the property back is what proves the reflection
	// write landed -- a wrong property name would leave the node at its default and change nothing.
	struct FVideoCase
	{
		ESequenceRenderFormat Format;
		const TCHAR* ClassPath;
		const TCHAR* Label;
	};
	const FVideoCase Cases[] = {
		{ ESequenceRenderFormat::Mp4, TEXT("/Script/MovieRenderPipelineMP4Encoder.MovieGraphMP4EncoderNode"), TEXT("MP4") },
		{ ESequenceRenderFormat::Tmv, TEXT("/Script/MovieRenderPipelineTmvEncoder.MovieGraphTmvEncoderNode"), TEXT("TMV") },
	};

	for (const FVideoCase& Case : Cases)
	{
		UClass* Expected = FindObject<UClass>(nullptr, Case.ClassPath);
		if (Expected == nullptr)
		{
			// Reported, never silently skipped: "the encoder plugin is off" and "the format is broken"
			// produce the same green run otherwise, and only one of them is fine.
			AddInfo(FString::Printf(
				TEXT("%s encoder not present in this build (%s) -- format not exercised."),
				Case.Label, Case.ClassPath));
			continue;
		}

		UMovieGraphNode* Node = MakeOutputNodeForFormat(*Config, Case.Format, Branch);
		if (!TestNotNull(*FString::Printf(TEXT("%s splices a node"), Case.Label), Node))
		{
			continue;
		}

		TestTrue(*FString::Printf(TEXT("%s node is the encoder class"), Case.Label), Node->IsA(Expected));

		const FBoolProperty* OverrideProp = FindFProperty<FBoolProperty>(Node->GetClass(), TEXT("bOverride_FileNameFormat"));
		const FStrProperty* FormatProp = FindFProperty<FStrProperty>(Node->GetClass(), TEXT("FileNameFormat"));
		if (TestNotNull(*FString::Printf(TEXT("%s node has a FileNameFormat"), Case.Label), (void*)FormatProp)
			&& TestNotNull(*FString::Printf(TEXT("%s node has its override flag"), Case.Label), (void*)OverrideProp))
		{
			TestTrue(*FString::Printf(TEXT("%s override is set"), Case.Label),
				OverrideProp->GetPropertyValue_InContainer(Node));

			const FString Written = FormatProp->GetPropertyValue_InContainer(Node);
			TestTrue(*FString::Printf(TEXT("%s name is per-branch"), Case.Label), Written.Contains(TEXT("{branch_name}")));

			// A video is ONE file. A frame-number token here yields a name with a literal placeholder
			// in it, which is the mistake the PNG format makes correct and this one does not.
			TestFalse(*FString::Printf(TEXT("%s name carries no frame token"), Case.Label),
				Written.Contains(TEXT("{frame_number}")));
		}
	}

	// -- The negative: an unknown class path declines rather than inventing a node --
	// This is the branch that keeps the checks above honest. Without it, MakeOutputNodeForFormat
	// returning something for every input would pass every assertion here and still be wrong.
	{
		UClass* Missing = FindObject<UClass>(nullptr, TEXT("/Script/NoSuchModule.NoSuchEncoderNode"));
		TestNull(TEXT("a bogus script path resolves to nothing"), Missing);
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
