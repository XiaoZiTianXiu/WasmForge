// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasLlmRun.h"
#include "Modules/ModuleManager.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "HAL/FileManager.h"
#include "HttpManager.h"
#include "HttpModule.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "Interfaces/IHttpRequest.h"
#include "UnrealCanvasBoardDoc.h"
#include "UnrealCanvasLlmTransport.h"
#include "UnrealCanvasNodeResult.h"
#include "UnrealCanvasResultCache.h"
#include "UnrealCanvasRunCoordinator.h"
#include "UnrealCanvasRunStateStore.h"
#include "UnrealCanvasTestFlags.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Tests/UnrealCanvasTestContainer.h"

/**
 * The half of the LLM route that only a real call can check.
 *
 * FUnrealCanvasLlmRequest's suite covers everything decidable from a document. What it cannot cover is the
 * part where this build's idea of the wire meets Anthropic's: a header the API rejects, a body
 * field renamed, a response whose text lives somewhere else. Those fail identically to a missing key
 * from inside the editor -- the node goes red and says something plausible -- so the only way to
 * know the contract holds is to make the call.
 *
 * **Skips rather than fails when no key is configured.** A developer with no Anthropic key set is not
 * a broken build, and a suite that goes red on their machine is a suite they learn to ignore. The
 * skip is loud in the log and names the setting to fill in.
 */
namespace UnrealCanvasLlmRunTest
{
	using UnrealCanvasTest::FMemoryContainer;

	/** One llm node, asking for the shortest answer that still proves a round trip happened. */
	const FString LiveCanvas = TEXT(R"JSON(
{
  "id": "cnv-llm-live",
  "name": "LLM Live",
  "nodes": [
    {
      "id": "llm-live", "kind": "llm", "name": "Live", "x": 0, "y": 0,
      "params": {
        "prompt": "Reply with exactly one word: ok",
        "maxTokens": 32,
        "systemPrompt": "Answer with a single lowercase word and no punctuation."
      },
      "pins": [ { "id": "p-live-out", "name": "text", "dataType": "text", "direction": "output" } ]
    }
  ],
  "edges": []
}
)JSON");

	/**
	 * Drive HTTP and the core ticker until `Predicate` holds, or the deadline passes.
	 *
	 * Nothing pumps either one in an automation run, so a request issued here would otherwise never
	 * complete. The ticker matters as much as the HTTP manager: the run's own completion path goes
	 * through a document save, and a loop that only pumped HTTP would see the reply arrive and the run
	 * never finish.
	 */
	bool PumpUntil(TFunctionRef<bool()> Predicate, double TimeoutSeconds)
	{
		const double Deadline = FPlatformTime::Seconds() + TimeoutSeconds;
		while (!Predicate() && FPlatformTime::Seconds() < Deadline)
		{
			FHttpModule::Get().GetHttpManager().Tick(0.01f);
			FTSTicker::GetCoreTicker().Tick(0.01f);
			FPlatformProcess::Sleep(0.01f);
		}
		return Predicate();
	}

	/**
	 * A solid-colour PNG on disk, so the vision path has a real file to read.
	 *
	 * Synthesised rather than checked in or borrowed from the result store: a fixture image in the repo
	 * is a fixture that rots, and a path into somebody's blob store is a test that passes only on the
	 * machine it was written on.
	 *
	 * 64 square rather than 1x1 -- some vision endpoints reject degenerate dimensions, and a test that
	 * failed for that reason would look exactly like the failure it exists to detect.
	 */
	bool WriteSolidPng(const FString& Path, uint8 B, uint8 G, uint8 R, FString& OutError)
	{
		IImageWrapperModule* Module = FModuleManager::Get().LoadModulePtr<IImageWrapperModule>(TEXT("ImageWrapper"));
		if (!Module)
		{
			OutError = TEXT("the ImageWrapper module is not available");
			return false;
		}

		const TSharedPtr<IImageWrapper> Wrapper = Module->CreateImageWrapper(EImageFormat::PNG);
		if (!Wrapper.IsValid())
		{
			OutError = TEXT("no PNG wrapper");
			return false;
		}

		constexpr int32 Side = 64;
		TArray<uint8> Pixels;
		Pixels.Reserve(Side * Side * 4);
		for (int32 Index = 0; Index < Side * Side; ++Index)
		{
			Pixels.Append({ B, G, R, 255 });
		}

		if (!Wrapper->SetRaw(Pixels.GetData(), Pixels.Num(), Side, Side, ERGBFormat::BGRA, 8))
		{
			OutError = TEXT("SetRaw refused the buffer");
			return false;
		}

		if (!FFileHelper::SaveArrayToFile(Wrapper->GetCompressed(100), *Path))
		{
			OutError = FString::Printf(TEXT("could not write %s"), *Path);
			return false;
		}
		return true;
	}

	/** What a live attempt left behind, so a test asserts on one value instead of five locals. */
	struct FLiveOutcome
	{
		/** No key on this machine. Not a failure -- see the note at the top of this file. */
		bool bSkipped = false;

		bool bSucceeded = false;

		/** The model's answer, read the way a node body reads it. */
		FString Text;

		FString Error;
	};

	/**
	 * Resolve credentials, run one node to completion, and read the result off the document.
	 *
	 * The answer is read through FUnrealCanvasNodeResult rather than by walking the JSON the writer just
	 * wrote, and that is the point of reading it here: the shape has to satisfy the READER. A check
	 * that re-walked the writer's own path would pass on a version nothing can display.
	 */
	FLiveOutcome RunLive(const FString& CanvasJson, const FString& CanvasId, const FString& NodeId)
	{
		FLiveOutcome Outcome;

		// Asked through the route's own resolver rather than by reading a setting here, so the test
		// cannot disagree with the runner about where a key comes from.
		bool bAuthAnswered = false;
		bool bHaveKey = false;
		FText AuthError;

		UnrealCanvasLlmTransport::ResolveAuth(
			[&](bool bSuccess, const UnrealCanvasLlmTransport::FAuth&, const FText& Error)
			{
				bAuthAnswered = true;
				bHaveKey = bSuccess;
				AuthError = Error;
			});

		// Answers inline when the key is in UE settings; the server fallback is a round trip.
		if (!PumpUntil([&] { return bAuthAnswered; }, 20.0))
		{
			Outcome.bSkipped = true;
			Outcome.Error = TEXT("credential resolution never completed.");
			return Outcome;
		}

		if (!bHaveKey)
		{
			Outcome.bSkipped = true;
			Outcome.Error = AuthError.ToString();
			return Outcome;
		}

		const TSharedRef<FUnrealCanvasBoardDoc> Doc =
			MakeShared<FUnrealCanvasBoardDoc>(MakeShared<FMemoryContainer>(CanvasJson, CanvasId));

		FText Error;
		if (!Doc->Load(Error))
		{
			Outcome.Error = Error.ToString();
			return Outcome;
		}

		const FUnrealCanvasRunKey Key{ CanvasId, NodeId };

		bool bFinished = false;
		FText FinishMessage;

		FDelegateHandle Handle = FUnrealCanvasLlmRun::Get().OnRunFinished().AddLambda(
			[&](const FUnrealCanvasRunKey& FinishedKey, bool bSuccess, const FText& Message)
			{
				if (FinishedKey == Key)
				{
					bFinished = true;
					Outcome.bSucceeded = bSuccess;
					FinishMessage = Message;
				}
			});

		// Unsubscribed on every path out, including the early returns below: the lambda captures locals
		// by reference and this delegate outlives the function.
		ON_SCOPE_EXIT{ FUnrealCanvasLlmRun::Get().OnRunFinished().Remove(Handle); };

		// Unconfigured: image inputs here are absolute paths written into the fixture, so nothing needs
		// rebasing through a store.
		const FUnrealCanvasResultCache Cache{};

		if (!FUnrealCanvasLlmRun::Get().Start(
			Doc, CanvasId, NodeId, FUnrealCanvasRunContext::FromCaches(),
			TArray<FString>(), FUnrealCanvasExternalInputs::None(), Error))
		{
			Outcome.Error = Error.ToString();
			return Outcome;
		}

		// Generous, because this is a real model and the point is the contract, not the latency.
		if (!PumpUntil([&] { return bFinished; }, 120.0))
		{
			FUnrealCanvasLlmRun::Get().Cancel(Key);
			Outcome.bSucceeded = false;
			Outcome.Error = TEXT("the call did not complete within 120s");
			return Outcome;
		}

		if (!Outcome.bSucceeded)
		{
			// The provider's own words when there are any -- a header the API rejects and a model
			// name it does not know are different problems, and this is what tells them apart.
			Outcome.Error = FinishMessage.ToString();
			return Outcome;
		}

		// Not "did it return 200". A version that reaches the document and still leaves the node looking
		// empty is the failure worth asserting against, and a status code cannot see it.
		Outcome.Text = FUnrealCanvasNodeResult::Resolve(Doc->FindNodeById(NodeId), CanvasId, Cache).Text;

		// Cleared, not left saying Done: the document is now the answer to what this node produced.
		if (FUnrealCanvasRunStateStore::Get().Find(Key) != nullptr)
		{
			Outcome.bSucceeded = false;
			Outcome.Error = TEXT("live run state was left behind after a successful run");
		}

		return Outcome;
	}
}

// ── Text ─────────────────────────────────────────────────────────────────────

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasLlmRunLiveTest, "UnrealCanvas.LlmRun.Live", UnrealCanvasTest::Flags)

bool FUnrealCanvasLlmRunLiveTest::RunTest(const FString&)
{
	using namespace UnrealCanvasLlmRunTest;

	const FLiveOutcome Outcome = RunLive(LiveCanvas, TEXT("cnv-llm-live"), TEXT("llm-live"));

	if (Outcome.bSkipped)
	{
		AddInfo(FString::Printf(
			TEXT("Skipping the live LLM call: %s Set a key in Project Settings -> Plugins -> Anthropic Service."),
			*Outcome.Error));
		return true;
	}

	AddInfo(TEXT("Called Claude."));

	if (!TestTrue(TEXT("the run succeeded"), Outcome.bSucceeded))
	{
		AddError(FString::Printf(TEXT("Live LLM call failed: %s"), *Outcome.Error));
		return false;
	}

	TestTrue(TEXT("the node now has text to show"), !Outcome.Text.IsEmpty());
	AddInfo(FString::Printf(TEXT("Claude replied: '%s'"), *Outcome.Text.TrimStartAndEnd().Left(120)));

	return true;
}

// ── Vision ───────────────────────────────────────────────────────────────────

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasLlmRunVisionTest, "UnrealCanvas.LlmRun.Vision", UnrealCanvasTest::Flags)

bool FUnrealCanvasLlmRunVisionTest::RunTest(const FString&)
{
	using namespace UnrealCanvasLlmRunTest;

	// A file, not a fixture string: the vision path reads bytes off disk, and the encode step is the
	// half of this route a document-only test cannot reach at all.
	const FString ImagePath = FPaths::ConvertRelativePathToFull(
		FPaths::Combine(FPaths::ProjectIntermediateDir(), TEXT("UnrealCanvasLlmVisionTest.png")));

	FString WriteError;
	if (!TestTrue(TEXT("the fixture image is written"), WriteSolidPng(ImagePath, 0, 0, 255, WriteError)))
	{
		AddError(WriteError);
		return false;
	}

	ON_SCOPE_EXIT{ IFileManager::Get().Delete(*ImagePath, /*RequireExists*/ false); };

	// Forward slashes, because the path is about to be embedded in JSON and a backslash there is an
	// escape sequence. UE hands out `/` on Windows anyway; this makes that a guarantee rather than a
	// thing that happens to hold.
	const FString JsonSafePath = ImagePath.Replace(TEXT("\\"), TEXT("/"));

	// The path goes in as the pin's own `value`, which is the shape an unwired image pin takes -- so
	// this exercises literal resolution as well as the encode.
	const FString VisionCanvas = FString::Printf(TEXT(R"JSON(
{
  "id": "cnv-llm-vision",
  "name": "LLM Vision",
  "nodes": [
    {
      "id": "llm-vision", "kind": "llm", "name": "Vision", "x": 0, "y": 0,
      "params": {
        "prompt": "Reply with exactly one word: the colour of Image 1.",
        "maxTokens": 32
      },
      "pins": [
        { "id": "p-v-img", "name": "Image 1", "dataType": "image", "direction": "input", "value": "%s" },
        { "id": "p-v-out", "name": "text",    "dataType": "text",  "direction": "output" }
      ]
    }
  ],
  "edges": []
}
)JSON"), *JsonSafePath);

	const FLiveOutcome Outcome = RunLive(VisionCanvas, TEXT("cnv-llm-vision"), TEXT("llm-vision"));

	if (Outcome.bSkipped)
	{
		AddInfo(FString::Printf(TEXT("Skipping the live vision call: %s"), *Outcome.Error));
		return true;
	}

	if (!TestTrue(TEXT("the vision run succeeded"), Outcome.bSucceeded))
	{
		AddError(FString::Printf(TEXT("Live vision call failed: %s"), *Outcome.Error));
		return false;
	}

	AddInfo(FString::Printf(TEXT("Claude replied: '%s'"), *Outcome.Text.TrimStartAndEnd().Left(120)));

	// The assertion that earns this test its cost. A 200 proves the body parsed; this proves the IMAGE
	// ARRIVED, and arrived under the label the prompt refers to. A run that dropped it comes back just
	// as fluent, saying it cannot see an image -- which passes every cheaper check there is.
	TestTrue(TEXT("the model saw the image it was pointed at"),
		Outcome.Text.Contains(TEXT("red"), ESearchCase::IgnoreCase));

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
