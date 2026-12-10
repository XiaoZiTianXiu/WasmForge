// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasResultPresentation.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "UnrealCanvasNodeResult.h"
#include "UnrealCanvasPreviewWidgetRegistry.h"
#include "UnrealCanvasResultCache.h"
#include "UnrealCanvasTestFlags.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "Widgets/SNullWidget.h"

/**
 * Which context a preview factory is actually handed -- the one decision Present makes on its own.
 *
 * Worth a test of its own because the first version of the still-only rule read "exempt anything
 * carrying text", which sounds like a statement about text results and is not one: FUnrealCanvasNodeResult
 * falls back to the node's own prompt param, so a video generator carries text too, and the exemption
 * spared exactly the results it was written to catch. Nothing downstream could report that -- the
 * grid cell had a video widget in it, which is what it had before the rule existed.
 *
 * Asserted through a recording factory rather than through real viewers: what is being tested is the
 * retarget, and a real viewer would drag in a media player, a decode and a live-media slot to observe
 * it through.
 */
namespace UnrealCanvasResultPresentationTest
{
	/** Accepts everything, builds nothing, remembers what it was asked to show. */
	class FRecordingFactory : public IUnrealCanvasPreviewWidgetFactory
	{
	public:
		static FName Name()
		{
			static const FName Value(TEXT("UnrealCanvasTestRecordingPreview"));
			return Value;
		}

		virtual bool CanPreview(const FUnrealCanvasPreviewContext& Context) const override { return true; }

		virtual TSharedRef<SWidget> MakePreview(const FUnrealCanvasPreviewContext& Context) override
		{
			Last = Context;
			++Calls;
			return SNullWidget::NullWidget;
		}

		virtual FName GetFactoryName() const override { return Name(); }

		// Above every real factory: the editor registers its own during startup, and this test runs
		// inside that editor. Without this the image factory would answer for the image case and the
		// recording would be of whatever happened to win, not of what Present decided.
		virtual int32 GetPriority() const override { return 1000; }

		FUnrealCanvasPreviewContext Last;
		int32 Calls = 0;
	};

	/** A video result the way a generator leaves one: a file to show, and the prompt that made it. */
	FUnrealCanvasPreviewContext MakeVideoContext()
	{
		FUnrealCanvasPreviewContext Context;
		Context.CanvasId = TEXT("canvas-presentation");
		Context.NodeId = TEXT("node-presentation");
		Context.VersionId = TEXT("v-presentation");
		Context.AbsoluteFilePath = TEXT("D:/fixture-test/does-not-exist/original.mp4");
		Context.FileExtension = TEXT("mp4");
		Context.OutputType = TEXT("video");
		Context.ContentHash = TEXT("0123456789abcdef");
		Context.Text = TEXT("a cinematic shot of a lighthouse");
		Context.DesiredMaxDim = 36;

		return Context;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUnrealCanvasResultPresentationStillOnlyTest, "UnrealCanvas.Presentation.StillOnly", UnrealCanvasTest::Flags)

bool FUnrealCanvasResultPresentationStillOnlyTest::RunTest(const FString& Parameters)
{
	using namespace UnrealCanvasResultPresentationTest;

	const TSharedRef<FRecordingFactory> Recorder = MakeShared<FRecordingFactory>();
	FUnrealCanvasPreviewWidgetRegistry::Get().RegisterFactory(Recorder);

	// The registry is process-wide and this editor keeps drawing after the test: an early return that
	// left an accept-everything factory at priority 1000 registered would blank every node body on
	// every canvas for the rest of the session.
	ON_SCOPE_EXIT{ FUnrealCanvasPreviewWidgetRegistry::Get().UnregisterFactory(FRecordingFactory::Name()); };

	FUnrealCanvasNodeResult Result;
	Result.bHasVersion = true;
	Result.VersionId = TEXT("v-presentation");

	// ── A node body sees the deliverable, whatever it is ───────────────────────
	const FUnrealCanvasPreviewContext Video = MakeVideoContext();
	UnrealCanvasResultPresentation::Present(Video, Result);

	if (!TestEqual(TEXT("the factory was asked to build something"), Recorder->Calls, 1))
	{
		return false;
	}

	TestEqual(TEXT("a node body is handed the video itself"), Recorder->Last.AbsoluteFilePath, Video.AbsoluteFilePath);
	TestEqual(TEXT("and its text, which is the node's prompt"), Recorder->Last.Text, Video.Text);

	// ── A still-only hole does not, even though the result carries text ────────
	// The regression: a text-shaped exemption let this case through with its decoder intact. There is
	// no cache entry for this fixture, so the retarget resolves to nothing -- which is the point. What
	// is asserted is that the factory is handed a context aimed somewhere else entirely.
	FUnrealCanvasPreviewContext Cell = MakeVideoContext();
	Cell.bStillOnly = true;
	UnrealCanvasResultPresentation::Present(Cell, Result);

	TestEqual(TEXT("the factory was asked again"), Recorder->Calls, 2);
	TestTrue(TEXT("a still-only cell is not handed the video"), Recorder->Last.AbsoluteFilePath.IsEmpty());
	TestTrue(TEXT("nor an extension the path no longer has"), Recorder->Last.FileExtension.IsEmpty());
	TestTrue(TEXT("nor a hash addressing the deliverable"), Recorder->Last.ContentHash.IsEmpty());
	TestTrue(TEXT("nor the prompt, which would print into a thirty-pixel tile"), Recorder->Last.Text.IsEmpty());

	// ── An image is already a still, so it is passed through untouched ─────────
	// Otherwise every image cell in a summary grid would pay a cache lookup to be told to show the
	// file it was already showing.
	FUnrealCanvasPreviewContext Image = MakeVideoContext();
	Image.bStillOnly = true;
	Image.AbsoluteFilePath = TEXT("D:/fixture-test/does-not-exist/result.png");
	Image.FileExtension = TEXT("png");
	Image.OutputType = TEXT("image");
	UnrealCanvasResultPresentation::Present(Image, Result);

	TestEqual(TEXT("an image cell keeps its own file"), Recorder->Last.AbsoluteFilePath, Image.AbsoluteFilePath);
	TestEqual(TEXT("and its hash, which still addresses what is on screen"), Recorder->Last.ContentHash, Image.ContentHash);

	// ── A result whose deliverable IS text keeps it ────────────────────────────
	// Reading a prompt in a cell is the whole reason that cell is there, and there is nothing to
	// retarget to: a text result has no file to stand in for.
	FUnrealCanvasPreviewContext TextOnly;
	TextOnly.CanvasId = Image.CanvasId;
	TextOnly.NodeId = Image.NodeId;
	TextOnly.bStillOnly = true;
	TextOnly.DesiredMaxDim = 36;
	TextOnly.Text = TEXT("golden hour, low angle");
	UnrealCanvasResultPresentation::Present(TextOnly, Result);

	TestEqual(TEXT("a text result is still shown as text"), Recorder->Last.Text, TextOnly.Text);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUnrealCanvasResultPresentationEmptyReasonTest, "UnrealCanvas.Presentation.EmptyReason", UnrealCanvasTest::Flags)

bool FUnrealCanvasResultPresentationEmptyReasonTest::RunTest(const FString& Parameters)
{
	// The other half of Present, and the half a user reads: when no factory answers, WHY is the box
	// empty. Every branch of it is a sentence someone acts on, and the difference between two of them
	// is the difference between "wait" and "this will never appear".
	//
	// Nothing is registered here on purpose. The recording factory in the test above accepts
	// everything, which is exactly the wrong shape for this: what is under test is the path taken when
	// nothing accepts. The editor's real factories are registered and will answer for a context that
	// names a real decodable file -- so every context below names none, which is also the honest shape
	// of the cases being described.
	FUnrealCanvasPreviewContext Context;
	Context.CanvasId = TEXT("canvas-reason");
	Context.NodeId = TEXT("node-reason");

	const auto ReasonFor = [&Context](const FUnrealCanvasNodeResult& Result)
	{
		return UnrealCanvasResultPresentation::Present(Context, Result).Reason.ToString();
	};

	// ── Never ran, named nothing: silence ──────────────────────────────────────
	// Load-bearing. Most nodes on most canvases are in this state, and a notice in each of them turns
	// a working graph into a wall of complaints.
	{
		const FUnrealCanvasNodeResult Fresh;
		TestTrue(TEXT("a node that has never run says nothing"), ReasonFor(Fresh).IsEmpty());
	}

	// ── Never ran, but names a file that is not there ──────────────────────────
	// An image input pointed at something since moved or deleted. This branch exists because of the
	// resolver's prune: a dead path used to survive into `PrimaryFile`, where it claimed an image
	// viewer and drew an empty box, and pruning it without saying anything would have replaced that
	// empty box with an emptier one. Both read as "still loading" -- the actual user report.
	{
		FUnrealCanvasNodeResult Missing;
		Missing.MissingPrimaryFile = TEXT("C:/Users/someone-else/pasted-image.png");
		TestEqual(TEXT("a source file that is gone is named as such"), ReasonFor(Missing),
			TEXT("source file not found"));
	}

	// Everything below describes a node that HAS run, and every one of those branches sits behind
	// "are the storage roots known yet" -- because until they are, no lookup has actually failed and
	// reporting a missing result would send someone hunting for a file that is exactly where it should
	// be. In an editor that has not reached a server, that guard answers first and legitimately, so the
	// rest is reported as skipped rather than quietly asserted against the wrong branch.
	if (!FUnrealCanvasResultCache::Get().IsConfigured())
	{
		AddInfo(TEXT("SKIP: storage roots are not configured, so every versioned case reads 'resolving storage…'."));
		return true;
	}

	// ── Ran, and its bytes are not on this machine ─────────────────────────────
	// The canvas-copied-from-another-workstation case, which is most of what a shared corpus is.
	{
		FUnrealCanvasNodeResult Gone;
		Gone.bHasVersion = true;
		Gone.MissingPrimaryFile = TEXT("C:/Users/someone-else/blobs/ab/abcdef.png");
		TestEqual(TEXT("a result whose bytes are gone is distinguished from one that never ran"),
			ReasonFor(Gone), TEXT("result not found on disk"));
	}

	// ── Ran, produced nothing this editor can find ─────────────────────────────
	// Same sentence as above, deliberately: to a user the two are the same fact, and the path that
	// went missing is on `MissingPrimaryFile` for a diagnostic rather than for the tile.
	{
		FUnrealCanvasNodeResult Empty;
		Empty.bHasVersion = true;
		TestEqual(TEXT("a version with nothing behind it reads the same way"), ReasonFor(Empty),
			TEXT("result not found on disk"));
	}

	// ── Ran, and the web can draw it but this engine cannot ────────────────────
	// Named rather than blamed on the result: the bytes are right there in the document, and saying
	// which format turns "the native UI is broken" into something fixable.
	{
		FUnrealCanvasNodeResult Inline;
		Inline.bHasVersion = true;
		Inline.InlinePreviewMimeType = TEXT("image/webp");
		TestEqual(TEXT("an undecodable inline preview names its type"), ReasonFor(Inline),
			TEXT("preview is image/webp (no in-engine decoder)"));
	}

	// ── A subgraph snapshot, whose deliverable lives one level down ────────────
	{
		FUnrealCanvasNodeResult Snapshot;
		Snapshot.bHasVersion = true;
		Snapshot.bIsSnapshot = true;
		TestEqual(TEXT("a snapshot says where its result actually lives"), ReasonFor(Snapshot),
			TEXT("subgraph result"));
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
