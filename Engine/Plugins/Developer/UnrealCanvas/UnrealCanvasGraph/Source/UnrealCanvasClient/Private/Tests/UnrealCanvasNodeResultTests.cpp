// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasNodeResult.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformMisc.h"
#include "UnrealCanvasExternalNames.h"
#include "UnrealCanvasFileTypes.h"
#include "UnrealCanvasResultCache.h"
#include "UnrealCanvasTestFlags.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

/**
 * What a node has to show.
 *
 * Worth testing precisely because it is invisible when it is wrong: a node body that resolves the
 * wrong file, or resolves nothing, renders as a plausible-looking empty box. The graph still draws,
 * nothing logs, and the only symptom is a canvas that looks less finished than it is. The chain has
 * four links that can each fail quietly -- which version is active, where its bytes are, which of
 * its files is the deliverable, and whether that file is one this engine can decode -- so each is
 * pinned here, and then the whole chain is run against the real corpus.
 */
namespace UnrealCanvasNodeResultTest
{
	TSharedPtr<FJsonObject> ParseObject(FAutomationTestBase& Test, const TCHAR* Json)
	{
		TSharedPtr<FJsonObject> Object;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(FString(Json));
		if (!FJsonSerializer::Deserialize(Reader, Object) || !Object.IsValid())
		{
			Test.AddError(FString::Printf(TEXT("test fixture is not valid JSON: %s"), Json));
		}
		return Object;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasFileTypesTest, "UnrealCanvas.NodeResult.FileTypes", UnrealCanvasTest::Flags)

bool FUnrealCanvasFileTypesTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("png is an image"), UnrealCanvasFileTypes::KindFromPath(TEXT("C:/x/a.png")), EUnrealCanvasMediaKind::Image);
	TestEqual(TEXT("extension matching is case-insensitive"),
		UnrealCanvasFileTypes::KindFromPath(TEXT("C:/x/a.PNG")), EUnrealCanvasMediaKind::Image);
	TestEqual(TEXT("mp4 is a video"), UnrealCanvasFileTypes::KindFromPath(TEXT("a.mp4")), EUnrealCanvasMediaKind::Video);
	TestEqual(TEXT("glb is a mesh"), UnrealCanvasFileTypes::KindFromPath(TEXT("a.glb")), EUnrealCanvasMediaKind::Mesh);

	// The one row of the table that is a judgement call rather than a fact, so it is the one worth
	// asserting: in Unreal Canvas a .ply is always a splat.
	TestEqual(TEXT("ply is a splat, not a mesh"), UnrealCanvasFileTypes::KindFromPath(TEXT("a.ply")), EUnrealCanvasMediaKind::Splat);

	// Real result files that no viewer will ever open. "Unknown" has to be a normal answer or the
	// primary-file choice below picks a depth buffer to show the user.
	TestEqual(TEXT("npy is not a media file"), UnrealCanvasFileTypes::KindFromPath(TEXT("a.npy")), EUnrealCanvasMediaKind::Unknown);
	TestEqual(TEXT("a file with no extension is unknown"), UnrealCanvasFileTypes::KindFromPath(TEXT("a")), EUnrealCanvasMediaKind::Unknown);

	// The split that exists because the web's answer and this engine's answer genuinely differ. Both
	// of these would be wrong if the renderable list had been ported across.
	TestTrue(TEXT("webp is an image"), UnrealCanvasFileTypes::KindFromPath(TEXT("a.webp")) == EUnrealCanvasMediaKind::Image);
	TestFalse(TEXT("...and this engine cannot decode it"), UnrealCanvasFileTypes::IsDecodableImageExtension(TEXT("webp")));
	TestTrue(TEXT("exr is decodable here, though a browser could not show it"),
		UnrealCanvasFileTypes::IsDecodableImageExtension(TEXT("exr")));

	TestEqual(TEXT("kind names match Unreal Canvas's output-type strings"),
		UnrealCanvasFileTypes::ToString(EUnrealCanvasMediaKind::Splat), FString(TEXT("splat")));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasNodeResultActiveVersionTest, "UnrealCanvas.NodeResult.ActiveVersion", UnrealCanvasTest::Flags)

bool FUnrealCanvasNodeResultActiveVersionTest::RunTest(const FString& Parameters)
{
	using namespace UnrealCanvasNodeResultTest;

	// The id and the index disagree on purpose. This is the case that decides which field is
	// authoritative, and the corpus contains it: a node whose versions were reordered leaves the index
	// pointing at someone else's result.
	{
		const TSharedPtr<FJsonObject> Node = ParseObject(*this, TEXT(R"JSON({
			"id": "n1",
			"activeVersionIndex": 0,
			"_activeVersionId": "v2",
			"versions": [
				{ "id": "v1", "type": "result", "files": [] },
				{ "id": "v2", "type": "result", "files": [] }
			]
		})JSON"));

		const FUnrealCanvasNodeResult Result = FUnrealCanvasNodeResult::FromNodeJson(Node);
		TestTrue(TEXT("the node has a version"), Result.bHasVersion);
		TestEqual(TEXT("the id wins over a stale index"), Result.VersionId, FString(TEXT("v2")));
		TestEqual(TEXT("...and the index reported is the one the id resolved to"), Result.VersionIndex, 1);
		TestEqual(TEXT("the version count is the whole history"), Result.VersionCount, 2);
	}

	// Documents written before `_activeVersionId` existed still have to open on the right version.
	{
		const TSharedPtr<FJsonObject> Node = ParseObject(*this, TEXT(R"JSON({
			"id": "n1", "activeVersionIndex": 1,
			"versions": [ { "id": "v1" }, { "id": "v2" } ]
		})JSON"));

		const FUnrealCanvasNodeResult Result = FUnrealCanvasNodeResult::FromNodeJson(Node);
		TestEqual(TEXT("the index is used when no id is recorded"), Result.VersionId, FString(TEXT("v2")));
	}

	// An id that names nothing, or an index off the end, is corruption -- and the newest version is a
	// better answer than a blank node.
	{
		const TSharedPtr<FJsonObject> Node = ParseObject(*this, TEXT(R"JSON({
			"id": "n1", "activeVersionIndex": 7, "_activeVersionId": "gone",
			"versions": [ { "id": "v1" }, { "id": "v2" } ]
		})JSON"));

		const FUnrealCanvasNodeResult Result = FUnrealCanvasNodeResult::FromNodeJson(Node);
		TestEqual(TEXT("an unresolvable pointer falls back to the newest version"), Result.VersionId, FString(TEXT("v2")));
	}

	// "Never ran" is a distinct state from "ran and produced nothing showable", and the node body
	// draws them differently.
	{
		const TSharedPtr<FJsonObject> Node = ParseObject(*this, TEXT(R"JSON({ "id": "n1", "versions": [] })JSON"));
		const FUnrealCanvasNodeResult Result = FUnrealCanvasNodeResult::FromNodeJson(Node);
		TestFalse(TEXT("a node with no versions has no version"), Result.bHasVersion);
		TestFalse(TEXT("...and nothing to draw"), Result.HasContent());
	}

	// A subgraph or workflow run. Its deliverable lives on a node inside the child canvas, so the
	// resolver must not go looking for bytes in this node's own cache entry.
	{
		const TSharedPtr<FJsonObject> Node = ParseObject(*this, TEXT(R"JSON({
			"id": "n1", "_activeVersionId": "v1",
			"versions": [ { "id": "v1", "type": "snapshot", "canvasId": "child-canvas", "files": [] } ]
		})JSON"));

		const FUnrealCanvasNodeResult Result = FUnrealCanvasNodeResult::FromNodeJson(Node);
		TestTrue(TEXT("a snapshot version is recognised"), Result.bIsSnapshot);
		TestEqual(TEXT("...and names its child canvas"), Result.ChildCanvasId, FString(TEXT("child-canvas")));
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasNodeResultVersionListTest, "UnrealCanvas.NodeResult.VersionList", UnrealCanvasTest::Flags)

bool FUnrealCanvasNodeResultVersionListTest::RunTest(const FString& Parameters)
{
	using namespace UnrealCanvasNodeResultTest;

	// Three versions, active in the middle, each with its own file. This is what a versions strip
	// draws, and every assertion below is one a strip gets silently wrong: showing the newest instead
	// of the active one, compacting a damaged entry so the tiles shift left, or resolving a tile
	// against the active version regardless of which tile was clicked.
	{
		const TSharedPtr<FJsonObject> Node = ParseObject(*this, TEXT(R"JSON({
			"id": "n1",
			"_activeVersionId": "v2",
			"versions": [
				{ "id": "v1", "type": "result", "createdAt": "2026-01-01T00:00:00Z", "files": ["C:/c/one.png"] },
				{ "id": "v2", "type": "result", "createdAt": "2026-01-02T00:00:00Z", "files": ["C:/c/two.png"] },
				{ "id": "v3", "type": "result", "createdAt": "2026-01-03T00:00:00Z", "files": ["C:/c/three.png"] }
			]
		})JSON"));

		const TArray<FUnrealCanvasVersionRef> Versions = FUnrealCanvasNodeResult::ListVersions(Node);
		TestEqual(TEXT("every version is listed"), Versions.Num(), 3);
		TestEqual(TEXT("oldest first, as the document records them"), Versions[0].Id, FString(TEXT("v1")));
		TestEqual(TEXT("indices are positions in versions[]"), Versions[2].Index, 2);
		TestEqual(TEXT("createdAt comes through for the strip's label"),
			Versions[0].CreatedAt, FString(TEXT("2026-01-01T00:00:00Z")));

		TestFalse(TEXT("the first version is not the active one"), Versions[0].bIsActive);
		TestTrue(TEXT("the active flag follows _activeVersionId, not the newest"), Versions[1].bIsActive);
		TestFalse(TEXT("...and only one entry carries it"), Versions[2].bIsActive);

		// The whole point of the index parameter: a strip tile resolves ITS version, not the node's.
		const FUnrealCanvasNodeResult First = FUnrealCanvasNodeResult::FromNodeJson(Node, 0);
		TestEqual(TEXT("resolving by index reads that version"), First.VersionId, FString(TEXT("v1")));
		TestEqual(TEXT("...and its file, not the active one's"), First.PrimaryFile, FString(TEXT("C:/c/one.png")));

		const FUnrealCanvasNodeResult Active = FUnrealCanvasNodeResult::FromNodeJson(Node);
		TestEqual(TEXT("no index still means the active version"), Active.VersionId, FString(TEXT("v2")));

		// A strip whose node was re-run between layout and click asks for an index that no longer
		// exists. Falling back to the active version keeps the pane showing the node's real answer;
		// returning nothing would blank the view on a race the user cannot see.
		const FUnrealCanvasNodeResult OffEnd = FUnrealCanvasNodeResult::FromNodeJson(Node, 9);
		TestEqual(TEXT("an out-of-range index falls back to the active version"), OffEnd.VersionId, FString(TEXT("v2")));
	}

	// A damaged entry must not shift the ones after it: the strip's tile positions are versions[]
	// positions, and a compacted list makes every later tile show its neighbour's result.
	{
		const TSharedPtr<FJsonObject> Node = ParseObject(*this, TEXT(R"JSON({
			"id": "n1", "_activeVersionId": "v2",
			"versions": [ "not-an-object", { "id": "v2", "files": [] } ]
		})JSON"));

		const TArray<FUnrealCanvasVersionRef> Versions = FUnrealCanvasNodeResult::ListVersions(Node);
		TestEqual(TEXT("the damaged entry keeps its slot"), Versions.Num(), 2);
		TestEqual(TEXT("...with no id"), Versions[0].Id, FString());
		TestEqual(TEXT("...and the real version keeps index 1"), Versions[1].Index, 1);
		TestTrue(TEXT("...and is still the active one"), Versions[1].bIsActive);
	}

	{
		const TSharedPtr<FJsonObject> Node = ParseObject(*this, TEXT(R"JSON({ "id": "n1", "versions": [] })JSON"));
		TestEqual(TEXT("a node that never ran lists nothing"), FUnrealCanvasNodeResult::ListVersions(Node).Num(), 0);
		TestEqual(TEXT("...and neither does a null node"),
			FUnrealCanvasNodeResult::ListVersions(TSharedPtr<FJsonObject>()).Num(), 0);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasNodeResultContentTest, "UnrealCanvas.NodeResult.Content", UnrealCanvasTest::Flags)

bool FUnrealCanvasNodeResultContentTest::RunTest(const FString& Parameters)
{
	using namespace UnrealCanvasNodeResultTest;

	// A mesh generation records its .glb next to a .npy from the same run, and the order it records
	// them in is the producer's business. Taking files[0] would show the user a numpy array.
	{
		const TSharedPtr<FJsonObject> Node = ParseObject(*this, TEXT(R"JSON({
			"id": "n1", "_activeVersionId": "v1",
			"versions": [ { "id": "v1", "type": "result", "files": ["C:/c/gauss.npy", "C:/c/mesh.glb"] } ]
		})JSON"));

		const FUnrealCanvasNodeResult Result = FUnrealCanvasNodeResult::FromNodeJson(Node);
		TestEqual(TEXT("the primary file is the first showable one"), Result.PrimaryFile, FString(TEXT("C:/c/mesh.glb")));
		TestEqual(TEXT("...and the kind follows the file, not the node"), Result.Kind, EUnrealCanvasMediaKind::Mesh);
		TestEqual(TEXT("every file is still available to a viewer that wants them"), Result.Files.Num(), 2);
	}

	// An unrealRender's passes live in `_outputValues`. The map is a TMap on this side, so without a
	// sort the node would show a different pass depending on hash order -- a bug that reproduces once
	// every few launches, which is the worst kind.
	{
		const TSharedPtr<FJsonObject> Node = ParseObject(*this, TEXT(R"JSON({
			"id": "n1", "_activeVersionId": "v1",
			"versions": [ { "id": "v1", "type": "result", "files": [], "metadata": { "_outputValues": {
				"normal": "C:/c/normal.png",
				"depth": "C:/c/depth.png",
				"beauty": "C:/c/beauty.png"
			} } } ]
		})JSON"));

		const FUnrealCanvasNodeResult Result = FUnrealCanvasNodeResult::FromNodeJson(Node);
		TestEqual(TEXT("named outputs are resolved in a stable order"), Result.PrimaryFile, FString(TEXT("C:/c/beauty.png")));
		TestEqual(TEXT("all three passes are collected"), Result.Files.Num(), 3);
	}

	// An LLM's result is a string in the same map. Same field, different kind of content -- which is
	// why the resolver sorts strings by what they look like rather than by which node produced them.
	{
		const TSharedPtr<FJsonObject> Node = ParseObject(*this, TEXT(R"JSON({
			"id": "n1", "_activeVersionId": "v1",
			"versions": [ { "id": "v1", "type": "result", "files": [],
				"metadata": { "_outputValues": { "text": "a wizard in a library" } } } ]
		})JSON"));

		const FUnrealCanvasNodeResult Result = FUnrealCanvasNodeResult::FromNodeJson(Node);
		TestEqual(TEXT("a non-path output value is text"), Result.Text, FString(TEXT("a wizard in a library")));
		TestEqual(TEXT("...and the node reads as a text node"), Result.Kind, EUnrealCanvasMediaKind::Text);
		TestTrue(TEXT("...with something to draw"), Result.HasContent());
		TestFalse(TEXT("...but no file to open"), Result.HasPreviewableFile());
	}

	// An image input the user dropped a file on has never run and never will. It is also the first
	// node of most graphs, so "nodes only show results" would leave every canvas starting on a blank.
	{
		const TSharedPtr<FJsonObject> Node = ParseObject(*this, TEXT(R"JSON({
			"id": "n1", "versions": [], "params": { "sourcePath": "C:/uploads/ref.jpg" }
		})JSON"));

		const FUnrealCanvasNodeResult Result = FUnrealCanvasNodeResult::FromNodeJson(Node);
		TestFalse(TEXT("no version"), Result.bHasVersion);
		TestEqual(TEXT("...but the dropped file is still the content"), Result.PrimaryFile, FString(TEXT("C:/uploads/ref.jpg")));
		TestEqual(TEXT("...and it is an image"), Result.Kind, EUnrealCanvasMediaKind::Image);
	}

	// Prompts and constants. The number case matters: a constant's `value` is a JSON number, and a
	// body that only reads strings shows an empty box for every constant on the canvas.
	{
		const TSharedPtr<FJsonObject> Node = ParseObject(*this, TEXT(R"JSON({
			"id": "n1", "versions": [], "params": { "text": "  a castle at dusk  " }
		})JSON"));
		TestEqual(TEXT("a prompt's text is its content"),
			FUnrealCanvasNodeResult::FromNodeJson(Node).Text, FString(TEXT("  a castle at dusk  ")));
	}
	{
		const TSharedPtr<FJsonObject> Node = ParseObject(*this, TEXT(R"JSON({
			"id": "n1", "versions": [], "params": { "value": 3.5 }
		})JSON"));
		const FUnrealCanvasNodeResult Result = FUnrealCanvasNodeResult::FromNodeJson(Node);
		TestTrue(TEXT("a numeric constant has content"), Result.HasContent());
		TestTrue(TEXT("...printed as its value"), Result.Text.StartsWith(TEXT("3.5")));
	}
	{
		// Whitespace is not content: an empty prompt should read as empty, not as a node holding a space.
		const TSharedPtr<FJsonObject> Node = ParseObject(*this, TEXT(R"JSON({
			"id": "n1", "versions": [], "params": { "text": "   " }
		})JSON"));
		TestFalse(TEXT("a blank prompt has no content"), FUnrealCanvasNodeResult::FromNodeJson(Node).HasContent());
	}

	// The web's instant-paint preview. It is read for its type and nothing else -- the payload is
	// webp, which this engine cannot decode, so knowing it is there is only useful for telling
	// "produced something we cannot show" apart from "produced nothing".
	{
		const TSharedPtr<FJsonObject> Node = ParseObject(*this, TEXT(R"JSON({
			"id": "n1", "_activeVersionId": "v1",
			"versions": [ { "id": "v1", "type": "result", "files": [],
				"bodyPreview": "data:image/webp;base64,UklGRhoAAABXRUJQ" } ]
		})JSON"));

		const FUnrealCanvasNodeResult Result = FUnrealCanvasNodeResult::FromNodeJson(Node);
		TestEqual(TEXT("the inline preview's type is read"), Result.InlinePreviewMimeType, FString(TEXT("image/webp")));
		TestFalse(TEXT("...and this engine cannot decode it"),
			UnrealCanvasFileTypes::IsDecodableImageExtension(TEXT("webp")));
		TestTrue(TEXT("the node ran"), Result.bHasVersion);
		TestFalse(TEXT("...and has nothing showable until the cache is consulted"), Result.HasContent());
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasResultCacheTest, "UnrealCanvas.NodeResult.ResultCache", UnrealCanvasTest::Flags)

bool FUnrealCanvasResultCacheTest::RunTest(const FString& Parameters)
{
	using namespace UnrealCanvasNodeResultTest;

	const FString Root = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("UnrealCanvasTests"), TEXT("cache-root"));
	const FString VersionDir = FPaths::Combine(Root, TEXT("index"), TEXT("canvas-1"), TEXT("node-1"), TEXT("v1"));
	IFileManager::Get().DeleteDirectory(*Root, /*bRequireExists*/ false, /*bTree*/ true);

	const FString ImagePath = FPaths::Combine(VersionDir, TEXT("out.png"));
	FFileHelper::SaveStringToFile(TEXT("not really a png"), *ImagePath);

	// The recorded path deliberately names a directory that does not exist. This is the state a
	// project lands in the moment its storage root moves, and re-basing onto the version directory is
	// what keeps every previously generated result visible instead of silently blanking the canvas.
	const FString Meta = FString::Printf(
		TEXT("{\"files\":[\"D:/old-storage-root/index/canvas-1/node-1/v1/out.png\",\"%s\"]}"),
		*FPaths::Combine(VersionDir, TEXT("missing.png")));
	FFileHelper::SaveStringToFile(Meta, *FPaths::Combine(VersionDir, TEXT("meta.json")));

	FUnrealCanvasResultCache Cache;
	TestFalse(TEXT("a cache with no roots is not configured"), Cache.IsConfigured());
	Cache.SetRoots({Root});
	TestTrue(TEXT("...and is once it has one"), Cache.IsConfigured());

	TArray<FString> Files;
	if (TestTrue(TEXT("the version's files are found"), Cache.ReadVersionFiles(TEXT("canvas-1"), TEXT("node-1"), TEXT("v1"), Files)))
	{
		TestEqual(TEXT("only files that exist are returned"), Files.Num(), 1);
		TestEqual(TEXT("a moved storage root is recovered by re-basing"), Files[0], ImagePath);
	}

	TestFalse(TEXT("a version with no cache entry reports absence rather than failing"),
		Cache.ReadVersionFiles(TEXT("canvas-1"), TEXT("node-1"), TEXT("v-none"), Files));
	TestEqual(TEXT("...and returns nothing"), Files.Num(), 0);

	// Mip selection. Getting this wrong is not a crash, it is a soft-looking node body or a 4K decode
	// for a 200px tile, so both directions are pinned.
	{
		const FString SmallMip = FString::Printf(TEXT("out-512.%s.jpg"), UE::UnrealCanvas::ExternalNames::MipVariantTag);
		const FString LargeMip = FString::Printf(TEXT("out-1024.%s.png"), UE::UnrealCanvas::ExternalNames::MipVariantTag);
		FFileHelper::SaveStringToFile(TEXT("x"), *FPaths::Combine(VersionDir, SmallMip));
		FFileHelper::SaveStringToFile(TEXT("x"), *FPaths::Combine(VersionDir, LargeMip));

		TestEqual(TEXT("a small tile takes the smallest sufficient variant"),
			FUnrealCanvasResultCache::FindDisplayFile(ImagePath, 400), FPaths::Combine(VersionDir, SmallMip));
		TestEqual(TEXT("a larger tile skips the variant that would look soft"),
			FUnrealCanvasResultCache::FindDisplayFile(ImagePath, 800), FPaths::Combine(VersionDir, LargeMip));
		TestEqual(TEXT("a request above every tier falls back to the source"),
			FUnrealCanvasResultCache::FindDisplayFile(ImagePath, 4096), ImagePath);
		TestEqual(TEXT("a source with no variants at all is still returned"),
			FUnrealCanvasResultCache::FindDisplayFile(FPaths::Combine(VersionDir, TEXT("other.png")), 400),
			FPaths::Combine(VersionDir, TEXT("other.png")));
	}

	// Storage is an overlay stack, not a path: a result written against one layer has to keep
	// resolving when another is mounted over it.
	{
		const FString SecondRoot = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("UnrealCanvasTests"), TEXT("cache-root-2"));
		const FString SecondVersionDir = FPaths::Combine(SecondRoot, TEXT("index"), TEXT("canvas-1"), TEXT("node-2"), TEXT("v1"));
		const FString SecondFile = FPaths::Combine(SecondVersionDir, TEXT("layered.png"));
		FFileHelper::SaveStringToFile(TEXT("x"), *SecondFile);
		FFileHelper::SaveStringToFile(FString::Printf(TEXT("{\"files\":[\"%s\"]}"), *SecondFile),
			*FPaths::Combine(SecondVersionDir, TEXT("meta.json")));

		FUnrealCanvasResultCache Layered;
		Layered.SetRoots({Root, SecondRoot});
		TArray<FString> LayeredFiles;
		TestTrue(TEXT("a result in a second storage layer resolves"),
			Layered.ReadVersionFiles(TEXT("canvas-1"), TEXT("node-2"), TEXT("v1"), LayeredFiles));

		// Windows separators, because that is how they arrive from the server.
		FUnrealCanvasResultCache Windowsy;
		Windowsy.SetRoots({Root.Replace(TEXT("/"), TEXT("\\"))});
		TArray<FString> WindowsyFiles;
		TestTrue(TEXT("a root written with backslashes resolves the same"),
			Windowsy.ReadVersionFiles(TEXT("canvas-1"), TEXT("node-1"), TEXT("v1"), WindowsyFiles));
	}

	// Full chain: the document says nothing about files, and the bytes still turn up.
	{
		const TSharedPtr<FJsonObject> Node = ParseObject(*this, TEXT(R"JSON({
			"id": "node-1", "_activeVersionId": "v1",
			"versions": [ { "id": "v1", "type": "result", "files": [],
				"bodyPreview": "data:image/webp;base64,UklGRhoAAABXRUJQ" } ]
		})JSON"));

		const FUnrealCanvasNodeResult FromDoc = FUnrealCanvasNodeResult::FromNodeJson(Node);
		TestFalse(TEXT("the document alone resolves no file"), FromDoc.HasPreviewableFile());

		const FUnrealCanvasNodeResult Resolved = FUnrealCanvasNodeResult::Resolve(Node, TEXT("canvas-1"), Cache);
		TestEqual(TEXT("the cache supplies what the document stripped"), Resolved.PrimaryFile, ImagePath);
		TestEqual(TEXT("...as an image"), Resolved.Kind, EUnrealCanvasMediaKind::Image);
	}

	// Paths recorded *inside* the document. `versions[].files` is stripped on save but
	// `metadata._outputValues` is not, so these are absolute paths from whichever machine ran the node
	// -- and unlike a missing entry, a wrong-machine path is not empty, so it used to be trusted and
	// used to make the node's own cache entry unreachable. This is the shape that had every video on a
	// shared canvas drawing "cannot decode video" with the bytes present on disk the whole time.
	{
		const FString BlobDir = FPaths::Combine(Root, TEXT("blobs"), TEXT("9e"), TEXT("cf"), TEXT("9ecfdeadbeef"));
		const FString BlobFile = FPaths::Combine(BlobDir, TEXT("Beauty.webm"));
		FFileHelper::SaveStringToFile(TEXT("not really a webm"), *BlobFile);

		const FString Foreign = FString::Printf(TEXT("C:/Users/someone.else/AppData/Roaming/%s/projects/_default/blobs/9e/cf/9ecfdeadbeef/Beauty.webm"),
			UE::UnrealCanvas::ExternalNames::DesktopAppId);
		TestFalse(TEXT("the foreign path really is absent, or this proves nothing"), FPaths::FileExists(Foreign));

		TestEqual(TEXT("a foreign content-addressed path re-bases onto the local root"),
			Cache.ResolveRecordedPath(Foreign), BlobFile);
		TestEqual(TEXT("a path that exists is returned untouched"),
			Cache.ResolveRecordedPath(BlobFile), BlobFile);
		TestEqual(TEXT("a path with no storage-shaped segment is left alone rather than guessed at"),
			Cache.ResolveRecordedPath(TEXT("D:/somewhere/else/clip.webm")), FString(TEXT("D:/somewhere/else/clip.webm")));
		TestEqual(TEXT("a storage-shaped path this machine does not have is left alone too"),
			Cache.ResolveRecordedPath(TEXT("C:/other/blobs/aa/bb/nope/clip.webm")), FString(TEXT("C:/other/blobs/aa/bb/nope/clip.webm")));
		TestEqual(TEXT("backslashes, because that is how the server writes them"),
			Cache.ResolveRecordedPath(Foreign.Replace(TEXT("/"), TEXT("\\"))), BlobFile);

		// End to end through the resolver, which is where the bug actually bit.
		const TSharedPtr<FJsonObject> VideoNode = ParseObject(*this, *FString::Printf(TEXT(R"JSON({
			"id": "node-9", "kind": "sequenceRender", "_activeVersionId": "v1",
			"versions": [ { "id": "v1", "type": "result",
				"metadata": { "_outputValues": { "Beauty": "%s" } } } ]
		})JSON"), *Foreign.Replace(TEXT("/"), TEXT("\\\\"))));

		const FUnrealCanvasNodeResult Raw = FUnrealCanvasNodeResult::FromNodeJson(VideoNode);
		TestTrue(TEXT("the document alone hands over a path"), Raw.HasPreviewableFile());
		TestFalse(TEXT("...which does not exist, so a viewer built on it can only fail"),
			FPaths::FileExists(Raw.PrimaryFile));

		const FUnrealCanvasNodeResult ResolvedVideo = FUnrealCanvasNodeResult::Resolve(VideoNode, TEXT("canvas-1"), Cache);
		TestEqual(TEXT("resolving re-bases the document's path onto this machine"), ResolvedVideo.PrimaryFile, BlobFile);
		TestEqual(TEXT("...and still calls it a video"), ResolvedVideo.Kind, EUnrealCanvasMediaKind::Video);
	}

	// A recorded path that re-basing cannot rescue must not shadow the node's own cache entry: the
	// cache is keyed by ids, so it is still right when the path is not. Before this, a non-empty
	// primary file skipped the cache lookup entirely.
	{
		const TSharedPtr<FJsonObject> StaleNode = ParseObject(*this, TEXT(R"JSON({
			"id": "node-1", "_activeVersionId": "v1",
			"versions": [ { "id": "v1", "type": "result",
				"metadata": { "_outputValues": { "Out": "D:/nowhere/at/all/out.png" } } } ]
		})JSON"));

		const FUnrealCanvasNodeResult Fallback = FUnrealCanvasNodeResult::Resolve(StaleNode, TEXT("canvas-1"), Cache);
		TestEqual(TEXT("an unresolvable document path falls back to the cache entry"), Fallback.PrimaryFile, ImagePath);
	}

	// An input node's file param is a FALLBACK, taken only because nothing else had answered yet, and
	// the cache answers later. Reported as a bug rather than found here: a node holding ONE pasted
	// image drew a pass picker with two entries, the second empty and hash-named. The two entries were
	// the same picture under two names -- the blob's `pasted-….png` and the upload's
	// `<uuid>-<stamp>-pasted-….png` -- because a pass id is the file's base name, so keeping both paths
	// is keeping two passes. The strip appears at two, so the whole defect is one extra array entry.
	{
		const FString PastedDir = FPaths::Combine(Root, TEXT("index"), TEXT("canvas-1"), TEXT("node-paste"), TEXT("v1"));
		const FString CachedPaste = FPaths::Combine(PastedDir, TEXT("pasted-1786030376100.png"));
		FFileHelper::SaveStringToFile(TEXT("x"), *CachedPaste);
		FFileHelper::SaveStringToFile(FString::Printf(TEXT("{\"files\":[\"%s\"]}"), *CachedPaste),
			*FPaths::Combine(PastedDir, TEXT("meta.json")));

		// The upload copy, named as the reported canvas names it: under the *uploading* machine's home
		// directory, which is the condition for the whole bug. A params path that opens is authoritative
		// and the cache is never consulted (asserted below), so the duplicate can only appear on a canvas
		// that arrived from somewhere else -- which is every shared canvas.
		const FString ForeignUpload = FString::Printf(TEXT("C:/Users/someone.else/AppData/Local/%s/%s/852e273b-1786030376100-pasted-1786030376100.png"),
			UE::UnrealCanvas::ExternalNames::DesktopAppId, UE::UnrealCanvas::ExternalNames::AppDataUploadsFolderName);
		TestFalse(TEXT("the foreign upload really is absent, or this proves nothing"), FPaths::FileExists(ForeignUpload));

		auto PastedImageNode = [this](const TCHAR* NodeId, const FString& SourcePath)
		{
			return ParseObject(*this, *FString::Printf(TEXT(R"JSON({
				"id": "%s", "kind": "imageInput", "_activeVersionId": "v1",
				"params": { "sourcePath": "%s" },
				"versions": [ { "id": "v1", "type": "result", "files": [] } ]
			})JSON"), NodeId, *SourcePath.Replace(TEXT("\\"), TEXT("\\\\"))));
		};

		const TSharedPtr<FJsonObject> PastedNode = PastedImageNode(TEXT("node-paste"), ForeignUpload);

		const FUnrealCanvasNodeResult FromDocOnly = FUnrealCanvasNodeResult::FromNodeJson(PastedNode);
		TestEqual(TEXT("with no cache the param path is the node's one file"), FromDocOnly.Files.Num(), 1);
		TestTrue(TEXT("...and says so, which is what makes it discardable later"), FromDocOnly.bFilesFromParams);

		const FUnrealCanvasNodeResult Pasted = FUnrealCanvasNodeResult::Resolve(PastedNode, TEXT("canvas-1"), Cache);
		TestEqual(TEXT("one pasted image resolves to one file, not to the same image twice"),
			Pasted.Files.Num(), 1);
		TestEqual(TEXT("...the cached blob, since that is what the node actually holds"),
			Pasted.PrimaryFile, CachedPaste);
		TestEqual(TEXT("...so there is one pass and the picker stays away"), Pasted.GetPassIds().Num(), 1);
		TestFalse(TEXT("...and nothing is left claiming to be from params"), Pasted.bFilesFromParams);

		// The gate that makes the discard above safe rather than merely tidy, and the reason it can be
		// unconditional: the cache is consulted only when the document's own answer will not open. A file
		// the user really did drop on this machine is never second-guessed.
		const FString LocalDrop = FPaths::Combine(Root, TEXT("uploads"), TEXT("dropped.png"));
		FFileHelper::SaveStringToFile(TEXT("x"), *LocalDrop);
		const FUnrealCanvasNodeResult Local = FUnrealCanvasNodeResult::Resolve(
			PastedImageNode(TEXT("node-paste"), LocalDrop), TEXT("canvas-1"), Cache);
		TestEqual(TEXT("a param path that opens is kept, cache entry or no cache entry"),
			Local.PrimaryFile, LocalDrop);
		TestTrue(TEXT("...and nothing is reported missing, because nothing was"),
			Local.MissingPrimaryFile.IsEmpty());

		// And the other side of it: a cache entry can name a blob that is no longer on disk. ReadVersionFiles
		// admits only files that exist, so that entry reads as absent and the param path -- the only thing
		// left that might ever open -- stands, rather than the node blanking over a cosmetic duplicate.
		const FString GoneDir = FPaths::Combine(Root, TEXT("index"), TEXT("canvas-1"), TEXT("node-gone"), TEXT("v1"));
		FFileHelper::SaveStringToFile(
			FString::Printf(TEXT("{\"files\":[\"%s\"]}"), *FPaths::Combine(GoneDir, TEXT("evaporated.png"))),
			*FPaths::Combine(GoneDir, TEXT("meta.json")));

		const FUnrealCanvasNodeResult Gone = FUnrealCanvasNodeResult::Resolve(
			PastedImageNode(TEXT("node-gone"), ForeignUpload), TEXT("canvas-1"), Cache);

		// Nothing this node names exists -- not the cache entry's blob, not the upload path. It used to
		// keep the upload path on the reasoning that it was "the only thing left that might ever open",
		// and that reasoning was wrong about what a kept path costs: `HasPreviewableFile()` says yes, the
		// registry hands out an image preview, the decode fails, and a node-body-sized tile does not show
		// its errors -- so the node drew an empty box indistinguishable from one still loading. That is
		// exactly the "some tiles never loaded" report. Dropping it lets the node reach
		// `UnrealCanvasResultPresentation`'s own answer, "result not found on disk".
		TestTrue(TEXT("a result with nothing on disk resolves to no file at all"), Gone.PrimaryFile.IsEmpty());
		TestEqual(TEXT("...and says which path went missing, so 'gone' and 'never ran' stay distinguishable"),
			Gone.MissingPrimaryFile, ForeignUpload);

	}

	IFileManager::Get().DeleteDirectory(*Root, /*bRequireExists*/ false, /*bTree*/ true);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasNodeResultRealCorpusTest, "UnrealCanvas.NodeResult.RealCorpus", UnrealCanvasTest::Flags)

bool FUnrealCanvasNodeResultRealCorpusTest::RunTest(const FString& Parameters)
{
	// The question a fixture cannot answer: on a real project, how many nodes actually paint? That
	// number is the honest measure of whether the native canvas looks like the web one or like a wall
	// of empty rectangles, and it is the thing to check before building the widget that draws them.
	const FString StorageRoot = FPlatformMisc::GetEnvironmentVariable(TEXT("UNREALCANVAS_STORAGE_ROOT"));
	if (StorageRoot.IsEmpty())
	{
		AddInfo(TEXT("SKIP: set UNREALCANVAS_STORAGE_ROOT to a Unreal Canvas storage root to resolve the real corpus."));
		return true;
	}

	const FString CanvasDir = FPaths::Combine(StorageRoot, TEXT("canvases"));
	TArray<FString> CanvasFiles;
	IFileManager::Get().FindFiles(CanvasFiles, *FPaths::Combine(CanvasDir, TEXT("*.json")), /*Files*/ true, /*Directories*/ false);
	if (CanvasFiles.IsEmpty())
	{
		AddInfo(FString::Printf(TEXT("SKIP: no canvases found under '%s'."), *CanvasDir));
		return true;
	}

	FUnrealCanvasResultCache Cache;
	Cache.SetRoots({StorageRoot});

	int32 Nodes = 0;
	int32 WithVersion = 0;
	int32 WithFile = 0;
	int32 WithText = 0;
	int32 Snapshots = 0;
	// No separate "paints" counter any more: post-prune, resolving a file and the file existing are the
	// same fact, and keeping two names for it invites them to drift apart in the readout.
	int32 MissingFile = 0;
	int32 MissingButWebPaints = 0;
	int32 MissingLocal = 0;
	int32 MissingForeignBlob = 0;
	int32 RescuedByLocalKnowledge = 0;
	int32 RescuedFromForeignPath = 0;
	int32 RescuedByRebase = 0;
	int32 InlineOnly = 0;
	int32 Undecodable = 0;
	TMap<FString, int32> KindCounts;

	for (const FString& File : CanvasFiles)
	{
		FString Json;
		if (!FFileHelper::LoadFileToString(Json, *FPaths::Combine(CanvasDir, File)))
		{
			continue;
		}

		TSharedPtr<FJsonObject> Canvas;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Json);
		if (!FJsonSerializer::Deserialize(Reader, Canvas) || !Canvas.IsValid())
		{
			continue;
		}

		const FString CanvasId = Canvas->GetStringField(TEXT("id"));
		const TArray<TSharedPtr<FJsonValue>>* NodeValues = nullptr;
		if (!Canvas->TryGetArrayField(TEXT("nodes"), NodeValues) || !NodeValues)
		{
			continue;
		}

		for (const TSharedPtr<FJsonValue>& NodeValue : *NodeValues)
		{
			const TSharedPtr<FJsonObject>* NodeObject = nullptr;
			if (!NodeValue.IsValid() || !NodeValue->TryGetObject(NodeObject) || !NodeObject)
			{
				continue;
			}

			++Nodes;
			const FUnrealCanvasNodeResult Result = FUnrealCanvasNodeResult::Resolve(*NodeObject, CanvasId, Cache);

			// What re-basing and the cache fallback are worth, measured rather than asserted: the
			// document's own answer, with no local knowledge applied. A node counted here would have
			// rendered as a failed viewer before, with its bytes sitting on this disk the whole time.
			{
				// `Raw` is document-only, so its path has to be stat'ed here; `Result` does not, because
				// `Resolve` now drops a primary that names nothing (asserted just below).
				const FUnrealCanvasNodeResult Raw = FUnrealCanvasNodeResult::FromNodeJson(*NodeObject);
				const bool bRawUsable = Raw.HasPreviewableFile() && FPaths::FileExists(Raw.PrimaryFile);
				if (!bRawUsable && Result.HasPreviewableFile())
				{
					++RescuedByLocalKnowledge;
					if (Raw.HasPreviewableFile())
					{
						// The document handed over a path and it did not exist. This bucket is the whole
						// delta of the `_outputValues` fix: a non-empty path used to satisfy the old
						// "is it empty?" test, which skipped the cache lookup, and nothing re-based it --
						// so every node counted here rendered as a failed viewer.
						++RescuedFromForeignPath;

						// Which mechanism did it. Worth separating: re-basing means the bytes were found
						// by content hash under a local root, the remainder means the path was beyond
						// rescue and the id-keyed cache entry answered instead.
						if (Result.PrimaryFile == Cache.ResolveRecordedPath(Raw.PrimaryFile))
						{
							++RescuedByRebase;
						}
					}
				}
			}

			if (Result.bHasVersion) { ++WithVersion; }
			if (Result.bIsSnapshot) { ++Snapshots; }
			if (!Result.Text.IsEmpty()) { ++WithText; }

			// Resolver self-consistency. These are the things that would be this code's fault, so these
			// are the things that fail the run -- as opposed to whether a file survives on a shared
			// corpus, which is measured below and is nobody's fault.
			if (Result.HasPreviewableFile() && Result.Kind == EUnrealCanvasMediaKind::Unknown)
			{
				AddError(FString::Printf(TEXT("%s: resolved '%s' but no kind for it"), *File, *Result.PrimaryFile));
			}
			if (Result.bHasVersion && !Result.Files.IsEmpty() && Result.PrimaryFile.IsEmpty()
				&& Result.Kind != EUnrealCanvasMediaKind::Unknown)
			{
				AddError(FString::Printf(TEXT("%s: has files but claims a kind with no primary file"), *File));
			}
			// The post-condition the prune establishes, checked against 283 real canvases rather than
			// against a fixture: after `Resolve`, a primary file EXISTS. Everything downstream leans on
			// it -- `HasPreviewableFile()` picks the viewer, and a node-body-sized image tile does not
			// show its decode errors, so a dead path here draws a silent empty box that a user reads as
			// "still loading". That was the reported symptom, and this is the assertion that keeps it
			// closed.
			if (Result.HasPreviewableFile() && !FPaths::FileExists(Result.PrimaryFile))
			{
				AddError(FString::Printf(
					TEXT("%s: resolved '%s', which is not on disk"), *File, *Result.PrimaryFile));
			}

			if (Result.HasPreviewableFile())
			{
				++WithFile;
				KindCounts.FindOrAdd(UnrealCanvasFileTypes::ToString(Result.Kind))++;

				if (!UnrealCanvasFileTypes::IsDecodableImageExtension(UnrealCanvasFileTypes::GetExtension(Result.PrimaryFile))
					&& Result.Kind == EUnrealCanvasMediaKind::Image)
				{
					++Undecodable;
				}
			}
			else if (!Result.MissingPrimaryFile.IsEmpty())
			{
				// Whether the bytes are still there is a property of the corpus, not of the resolver.
				// This storage root holds canvases shared from other people's machines, so it is full of
				// absolute paths under C:/Users/<someone else>, plus this machine's own results from a
				// cache layout that no longer exists. Counting them is the point: it is the difference
				// between "the resolver works" and "the canvas paints".
				//
				// Read from `MissingPrimaryFile` rather than from `PrimaryFile`, because the prune above
				// means a node in this state no longer HAS a primary file -- and that is exactly why the
				// field exists. Measuring this through a stat on the resolved path would have quietly
				// reported zero of everything below from the day the prune landed.
				++MissingFile;

				// Split by whose machine the path names. This used to read "a canvas shared from
				// another workstation carries absolute paths that were never going to resolve here",
				// which was wrong about a large subset and the wrongness cost real time: everything
				// under `blobs/` is content-addressed, so a foreign path's tail names the same bytes
				// on this machine, and `ResolveRecordedPath` now rescues exactly those. What is left
				// here is genuinely unresolvable -- paths with no storage-shaped segment, and blobs
				// this machine never had. A path still under this machine's own storage root is the
				// bucket that matters most: its bytes are simply gone.
				if (Result.MissingPrimaryFile.StartsWith(StorageRoot))
				{
					++MissingLocal;
				}
				else if (Result.MissingPrimaryFile.Contains(TEXT("/blobs/"), ESearchCase::IgnoreCase))
				{
					// Storage-shaped, re-basing was tried, and this machine does not have the blob.
					++MissingForeignBlob;
				}

				if (!Result.InlinePreviewMimeType.IsEmpty())
				{
					// The regression, precisely. The web UI draws these from the preview embedded in
					// the document; this editor cannot, because that preview is webp.
					++MissingButWebPaints;
				}
			}
			else if (!Result.InlinePreviewMimeType.IsEmpty())
			{
				// Ran, the web can draw it, and no path resolved at all.
				++InlineOnly;
			}
		}
	}

	AddInfo(FString::Printf(
		TEXT("corpus: %d canvases, %d nodes -- %d with a version, %d resolve a file that exists, %d text, %d snapshots"),
		CanvasFiles.Num(), Nodes, WithVersion, WithFile, WithText, Snapshots));
	AddInfo(FString::Printf(
		TEXT("gone: %d nodes named a file whose bytes are not here (%d under this machine's own storage, %d a blob it never had) -- each now says 'result not found on disk' rather than drawing an empty tile"),
		MissingFile, MissingLocal, MissingForeignBlob));
	AddInfo(FString::Printf(
		TEXT("rescued: %d nodes paint only because of local knowledge -- %d had a document path that did not exist (%d re-based by content hash, %d fell back to the cache entry), the other %d had no path at all"),
		RescuedByLocalKnowledge, RescuedFromForeignPath, RescuedByRebase,
		RescuedFromForeignPath - RescuedByRebase, RescuedByLocalKnowledge - RescuedFromForeignPath));
	AddInfo(FString::Printf(
		TEXT("regression: %d nodes the web draws from its inline preview and this editor cannot (%d missing bytes + %d no path); %d resolve an image this engine cannot decode"),
		MissingButWebPaints + InlineOnly, MissingButWebPaints, InlineOnly, Undecodable));

	KindCounts.KeySort([](const FString& A, const FString& B) { return A < B; });
	for (const TPair<FString, int32>& Pair : KindCounts)
	{
		AddInfo(FString::Printf(TEXT("  %s: %d"), *Pair.Key, Pair.Value));
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
