// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasFileTypes.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "UnrealCanvasTestFlags.h"
#include "Misc/AutomationTest.h"

/**
 * The family table, against the web registry it is the C++ answer to.
 *
 * A golden rather than a set of spot checks, because the defect this guards is DRIFT and drift is
 * invisible one assertion at a time: `src/lib/nodes/fileTypes.ts` gains an extension when a provider
 * starts returning one, nobody opens this plugin, and the result arrives as an unrecognised path --
 * which FUnrealCanvasArtifact::FromOutputValue then files as a text literal and the node draws as its own
 * filename. An audio generation that came back `.m4a` did exactly that until this test was written.
 *
 * Stated as one string per family so a diff names the extension rather than a count. The list is the
 * WEB's, verbatim, minus the two documented divergences below -- so syncing this file is reading the
 * two lists side by side, which is the only maintenance story that survives nobody remembering.
 *
 * Two deliberate divergences, both recorded here so a future sync does not "fix" them:
 *  - `json` is Text here and is not a text file on the web, whose text family is specifically the set
 *    that becomes a canvas NOTE.
 *  - the web's *renderable* subsets are not ported at all. `renderablePattern` answers "can Chromium
 *    paint this with an <img>", which includes `webp` and excludes `exr`; UE's answer is whatever
 *    IImageWrapper decodes, which is the reverse on both counts. That question is
 *    IsDecodableImageExtension's, and it is asked of the engine rather than of this table.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasFileTypesTableTest, "UnrealCanvas.FileTypes.Table", UnrealCanvasTest::Flags)

bool FUnrealCanvasFileTypesTableTest::RunTest(const FString&)
{
	// Every extension of one family, as the kinds they classify to. A row that reads back with the
	// family's own name repeated is a row that agrees.
	const auto Classify = [](const TCHAR* Extensions)
	{
		TArray<FString> Parts;
		FString(Extensions).ParseIntoArray(Parts, TEXT(" "), true);

		TArray<FString> Kinds;
		Kinds.Reserve(Parts.Num());
		for (const FString& Part : Parts)
		{
			Kinds.Add(UnrealCanvasFileTypes::ToString(UnrealCanvasFileTypes::KindFromExtension(Part)));
		}
		return FString::Join(Kinds, TEXT(" "));
	};

	const auto Repeated = [](const TCHAR* Kind, int32 Count)
	{
		TArray<FString> Words;
		for (int32 Index = 0; Index < Count; ++Index)
		{
			Words.Add(Kind);
		}
		return FString::Join(Words, TEXT(" "));
	};

	// IMAGE_EXTS: IMAGE_RENDERABLE_EXTS + IMAGE_OPAQUE_EXTS.
	TestEqual(TEXT("image"),
		Classify(TEXT("png jpg jpeg webp bmp gif exr tif tiff tga")), Repeated(TEXT("image"), 10));

	// video.pattern.
	TestEqual(TEXT("video"),
		Classify(TEXT("mp4 mov webm avi mkv")), Repeated(TEXT("video"), 5));

	// audio.pattern. `m4a` because the server's magic-byte sniffing materialises ISO-BMFF audio under
	// it; `pcm` because the pattern has it and detection is not playback.
	TestEqual(TEXT("audio"),
		Classify(TEXT("wav mp3 ogg flac m4a pcm")), Repeated(TEXT("audio"), 6));

	// MESH_EXTS: MESH_RENDERABLE_EXTS + MESH_OPAQUE_EXTS.
	TestEqual(TEXT("mesh"),
		Classify(TEXT("glb gltf fbx obj usdz")), Repeated(TEXT("mesh"), 5));

	// splat.pattern. `ply` is a SPLAT and not a mesh -- in Unreal Canvas it always is one, and the misfiling
	// would be silent (a mesh viewer handed a point cloud).
	TestEqual(TEXT("splat"),
		Classify(TEXT("ply spz splat ksplat")), Repeated(TEXT("splat"), 4));

	// text.pattern, plus this client's `json`.
	TestEqual(TEXT("text"),
		Classify(TEXT("txt text md markdown json")), Repeated(TEXT("text"), 5));

	// Unknown is a NORMAL answer and has to stay one: a result file no viewer will ever show must
	// classify as nothing rather than be volunteered into the nearest family. Asked of the enum rather
	// than of ToString, which spells Unknown as the EMPTY string -- that is deliberate (it is compared
	// against a schema's declared output type, and no schema declares "unknown") and it would make an
	// unclassified extension indistinguishable from a bug in this test's own joining.
	for (const TCHAR* Extension : { TEXT("npy"), TEXT("lsnap"), TEXT("zip"), TEXT("uasset") })
	{
		TestEqual(FString::Printf(TEXT("`%s` stays unknown"), Extension),
			UnrealCanvasFileTypes::KindFromExtension(Extension), EUnrealCanvasMediaKind::Unknown);
	}

	// Case and dots, since every caller reaches this through a path rather than through an extension.
	TestEqual(TEXT("a path is classified by its extension, case-insensitively"),
		UnrealCanvasFileTypes::ToString(UnrealCanvasFileTypes::KindFromPath(TEXT("D:/runs/Take_01.MP4"))),
		FString(TEXT("video")));
	TestEqual(TEXT("a dotted directory does not become an extension"),
		UnrealCanvasFileTypes::KindFromPath(TEXT("D:/v1.2/output")), EUnrealCanvasMediaKind::Unknown);

	// The one place the web's renderable half deliberately disagrees, asserted rather than described:
	// webp is an image this engine cannot decode, exr is an image it can.
	TestFalse(TEXT("webp is an image UE cannot decode"), UnrealCanvasFileTypes::IsDecodableImageExtension(TEXT("webp")));
	TestTrue(TEXT("exr is an image UE can decode"), UnrealCanvasFileTypes::IsDecodableImageExtension(TEXT("exr")));

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
