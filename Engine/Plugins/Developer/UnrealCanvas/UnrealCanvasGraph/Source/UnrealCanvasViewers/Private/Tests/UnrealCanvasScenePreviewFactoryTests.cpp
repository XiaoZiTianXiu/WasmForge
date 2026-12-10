// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasScenePreviewFactory.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Cache/UnrealCanvasAssetConversionCache.h"
#include "UnrealCanvasPreviewWidgetRegistry.h"
#include "UnrealCanvasTestFlags.h"
#include "Misc/AutomationTest.h"

/**
 * What the scene factory agrees to take, which is the only part of it that is decidable without an
 * importer, a viewport and a live-media slot.
 *
 * Worth its own test because the expensive half of this factory is invisible from outside it. Saying
 * yes here does not draw a mesh -- it builds an `FAdvancedPreviewScene`, a viewport client, an import
 * and a claim on the shared live-media pool -- so a wrong `yes` costs the same as a right one and looks
 * identical in a screenshot of the node that DID get a slot.
 *
 * That is exactly how the still-only case shipped wrong: the media factory declined `bStillOnly` and
 * this one did not, so every ninety-six-pixel strip cell holding a `.glb` with no recorded poster frame
 * opened a full preview scene to draw a thumbnail. Nothing reported it. The corpus audit counted those
 * cells as *resolved* -- twelve of them -- because a cell with a viewport in it is, by every measure
 * the audit had, a cell that drew something.
 */
namespace UnrealCanvasScenePreviewFactoryTest
{
	/** Sixty-four hex characters, which is what UUnrealCanvasAssetConversionCache::IsValidArtifactHash means
	 *  by a hash. Any shorter and the factory declines for a different reason than the one under test. */
	const TCHAR* const ValidHash =
		TEXT("0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef");

	/** A mesh result the way a generator leaves one, sized for a maximized surface. The file does not
	 *  exist and does not need to: CanPreview is a decision about the CONTEXT, and a factory that
	 *  touched the disk to answer it would stall every node body on a cold network mount. */
	FUnrealCanvasPreviewContext MakeMeshContext()
	{
		FUnrealCanvasPreviewContext Context;
		Context.CanvasId = TEXT("canvas-scene");
		Context.NodeId = TEXT("node-scene");
		Context.VersionId = TEXT("v-scene");
		Context.AbsoluteFilePath = TEXT("D:/fixture-test/does-not-exist/output.glb");
		Context.FileExtension = TEXT("glb");
		Context.OutputType = TEXT("mesh");
		Context.ContentHash = ValidHash;
		Context.DesiredMaxDim = 800;

		return Context;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUnrealCanvasScenePreviewFactoryAcceptsTest, "UnrealCanvas.ScenePreview.Accepts", UnrealCanvasTest::Flags)

bool FUnrealCanvasScenePreviewFactoryAcceptsTest::RunTest(const FString& Parameters)
{
	using namespace UnrealCanvasScenePreviewFactoryTest;

	FUnrealCanvasScenePreviewFactory Factory;

	// Guard, not an assertion about this factory. `glb` is registered as a conversion kind by
	// UnrealCanvasAssetCache, and if that registration ever moves out from under this build then every case
	// below would decline for a reason that has nothing to do with what is being tested -- and the test
	// would pass, loudly, while asserting nothing.
	if (!TestNotNull(TEXT("this build knows how to convert a .glb at all"),
		UUnrealCanvasAssetConversionCache::FindConversionKindForExtension(TEXT("glb"))))
	{
		return false;
	}

	// ── A maximized surface gets the viewer ────────────────────────────────────
	TestTrue(TEXT("a hashed mesh at full size is the case this factory exists for"),
		Factory.CanPreview(MakeMeshContext()));

	// ── A still-only hole does NOT, and this is the regression ─────────────────
	// A strip cell is ninety-six pixels. UnrealCanvasResultPresentation retargets such a context at the
	// version's recorded poster frame before the registry ever sees it, so reaching here at all means
	// the entry recorded no thumbnail -- and for THAT cell the honest answer is the version number, not
	// a preview scene built to rasterize one frame of a model nobody asked to look at.
	FUnrealCanvasPreviewContext Cell = MakeMeshContext();
	Cell.bStillOnly = true;
	Cell.DesiredMaxDim = 96;
	TestFalse(TEXT("a still-only cell does not open a preview scene to draw a thumbnail"),
		Factory.CanPreview(Cell));

	// ── Nothing to show ────────────────────────────────────────────────────────
	FUnrealCanvasPreviewContext NoFile = MakeMeshContext();
	NoFile.AbsoluteFilePath.Reset();
	TestFalse(TEXT("a result with no file is not a scene"), Factory.CanPreview(NoFile));

	// ── An extension no importer claims ────────────────────────────────────────
	// Routed on the CONVERSION kind rather than on a list of 3D-sounding suffixes, so a build without
	// the GaussianSplat plugin declines `.ply` here instead of accepting it and failing at import.
	FUnrealCanvasPreviewContext Unknown = MakeMeshContext();
	Unknown.AbsoluteFilePath = TEXT("D:/fixture-test/does-not-exist/output.qqq");
	Unknown.FileExtension = TEXT("qqq");
	TestFalse(TEXT("an extension no conversion kind claims is declined"), Factory.CanPreview(Unknown));

	// ── No hash, which is no address ───────────────────────────────────────────
	// The cache is keyed by (content hash, recipe). A result that cannot name a hash has no entry and
	// no way to get one, and a guessed key would resolve to some OTHER artifact's entry and mount it
	// with complete confidence -- the one outcome worse than an empty tile.
	FUnrealCanvasPreviewContext NoHash = MakeMeshContext();
	NoHash.ContentHash.Reset();
	TestFalse(TEXT("an unhashed result has no cache entry to mount"), Factory.CanPreview(NoHash));

	FUnrealCanvasPreviewContext ShortHash = MakeMeshContext();
	ShortHash.ContentHash = TEXT("0123456789abcdef");
	TestFalse(TEXT("nor does one carrying something that is not a hash"),
		Factory.CanPreview(ShortHash));

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
