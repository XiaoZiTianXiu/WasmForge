// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasResultCache.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "HAL/FileManager.h"
#include "UnrealCanvasTestFlags.h"
#include "Misc/AutomationTest.h"
#include "Misc/Base64.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

/**
 * The poster frame a cache entry carries as a `data:` URL, materialised as a file.
 *
 * Worth its own test because both halves fail silently. A thumb that is never rewritten shows the
 * previous run's picture for a node the user has just re-run -- and it is the *same* version id, so
 * nothing about the document says anything is stale. A thumb that is rewritten every time turns a
 * six-cell grid into six base64 decodes per rebuild, which nobody would notice until a canvas of
 * containers felt slow. So the assertions here are as much about what the second call does as about
 * what the first one produces.
 */
namespace UnrealCanvasResultCacheTest
{
	FString ScratchDir()
	{
		return FPaths::Combine(FPaths::AutomationTransientDir(), TEXT("UnrealCanvasResultCache"));
	}

	/** Bytes standing in for an encoded image. Never decoded here: this is the materialising step. */
	TArray<uint8> MakeBytes(uint8 Seed)
	{
		TArray<uint8> Bytes;
		Bytes.Reserve(64);
		for (int32 Index = 0; Index < 64; ++Index)
		{
			Bytes.Add(static_cast<uint8>(Seed + Index));
		}

		return Bytes;
	}

	/** Writes a cache entry whose `thumbnail` is the given data URL (omitted when empty). */
	bool WriteEntry(const FString& Root, const FString& VersionId, const FString& DataUrl)
	{
		FString Json = TEXT("{\"files\":[],\"id\":\"") + VersionId + TEXT("\"");
		if (!DataUrl.IsEmpty())
		{
			Json += TEXT(",\"thumbnail\":\"") + DataUrl + TEXT("\"");
		}
		Json += TEXT("}");

		const FString Path = FPaths::Combine(
			Root, TEXT("index"), TEXT("canvas"), TEXT("node"), VersionId, TEXT("meta.json"));

		return FFileHelper::SaveStringToFile(Json, *Path);
	}

	FString DataUrl(const TCHAR* Subtype, const TArray<uint8>& Bytes)
	{
		return FString::Printf(TEXT("data:image/%s;base64,%s"), Subtype, *FBase64::Encode(Bytes));
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FUnrealCanvasResultCacheStillImageTest, "UnrealCanvas.ResultCache.StillImage", UnrealCanvasTest::Flags)

bool FUnrealCanvasResultCacheStillImageTest::RunTest(const FString& Parameters)
{
	using namespace UnrealCanvasResultCacheTest;

	const FString Root = ScratchDir();
	IFileManager::Get().DeleteDirectory(*Root, false, true);

	// A local instance rather than the process-wide one: these roots are a fixture, and clobbering the
	// singleton would leave every later test resolving results against a scratch directory.
	FUnrealCanvasResultCache Cache;
	Cache.SetRoots({ Root });

	// ── A recorded jpeg becomes a file, byte for byte ──────────────────────────
	const TArray<uint8> First = MakeBytes(0);
	if (!TestTrue(TEXT("wrote the cache entry"), WriteEntry(Root, TEXT("v-jpeg"), DataUrl(TEXT("jpeg"), First))))
	{
		return false;
	}

	const FString Path = Cache.FindStillImage(TEXT("canvas"), TEXT("node"), TEXT("v-jpeg"));
	if (!TestFalse(TEXT("a recorded jpeg thumbnail resolves"), Path.IsEmpty()))
	{
		return false;
	}

	TestEqual(TEXT("named for the format it is"), FPaths::GetExtension(Path), TEXT("jpg"));
	TestTrue(TEXT("written under the derived-data directory"), Path.Contains(TEXT("/unreal-cache/thumbs/")));

	TArray<uint8> Written;
	TestTrue(TEXT("the file is readable"), FFileHelper::LoadFileToArray(Written, *Path));
	TestTrue(TEXT("the bytes survive the round trip"), Written == First);

	// ── The second call reuses the file rather than decoding again ─────────────
	// Proven by rewriting it with different bytes: a caller that re-decoded would put the original
	// bytes back, and the assertion below would read them.
	const TArray<uint8> Marker = MakeBytes(128);
	TestTrue(TEXT("could overwrite the thumb"), FFileHelper::SaveArrayToFile(Marker, *Path));

	TestEqual(TEXT("the same entry resolves to the same path"),
		Cache.FindStillImage(TEXT("canvas"), TEXT("node"), TEXT("v-jpeg")), Path);

	TestTrue(TEXT("the file is readable"), FFileHelper::LoadFileToArray(Written, *Path));
	TestTrue(TEXT("a cached thumb is not rebuilt"), Written == Marker);

	// ── A re-run into the same version directory invalidates it ────────────────
	// The case the version id alone cannot see: same canvas, same node, same version, new picture.
	const FString MetaPath = FPaths::Combine(
		Root, TEXT("index"), TEXT("canvas"), TEXT("node"), TEXT("v-jpeg"), TEXT("meta.json"));
	IFileManager::Get().SetTimeStamp(*MetaPath, IFileManager::Get().GetTimeStamp(*MetaPath) + FTimespan::FromHours(1));

	const FString Rerun = Cache.FindStillImage(TEXT("canvas"), TEXT("node"), TEXT("v-jpeg"));
	TestNotEqual(TEXT("a rewritten entry gets a new thumb"), Rerun, Path);
	TestTrue(TEXT("the file is readable"), FFileHelper::LoadFileToArray(Written, *Rerun));
	TestTrue(TEXT("and it holds the entry's own bytes again"), Written == First);

	// ── An undecodable format resolves to nothing, for now ─────────────────────
	// Never written out unchanged: a file no viewer can open is a worse answer than no file, because
	// the caller stops drawing its placeholder. It is instead handed to the server, which does have
	// a decoder for it -- so the empty here is "not yet" rather than "never", and that is a state the
	// caller has to be able to tell apart.
	WriteEntry(Root, TEXT("v-webp"), DataUrl(TEXT("webp"), First));
	TestTrue(TEXT("an undecodable thumbnail resolves to nothing"),
		Cache.FindStillImage(TEXT("canvas"), TEXT("node"), TEXT("v-webp")).IsEmpty());

	// ── ...and picks the conversion up wherever it lands ───────────────────────
	// The contract between the two halves of that path: the request writes `<stem>.png` and tells
	// nobody, and the next call finds it on the probe it was already doing. Asserted by planting the
	// file the conversion would have written, which also keeps this test offline -- the request itself
	// needs a server and a build with the route, neither of which an automation run has.
	//
	// The stem is derived from the jpeg result above rather than rebuilt here on purpose: rebuilding it
	// would be a second implementation of the naming rule, and the failure this guards against is
	// precisely the writer and the reader disagreeing about it. In the product that reads as a tile
	// that converts forever, once a second, with no error anywhere.
	const FString WebpMeta = FPaths::Combine(
		Root, TEXT("index"), TEXT("canvas"), TEXT("node"), TEXT("v-webp"), TEXT("meta.json"));
	const FString Converted = FPaths::Combine(
		FPaths::GetPath(Path),
		FString::Printf(TEXT("v-webp-%lld.png"), IFileManager::Get().GetTimeStamp(*WebpMeta).GetTicks()));

	TestTrue(TEXT("could plant a converted thumb"), FFileHelper::SaveArrayToFile(Marker, *Converted));

	EUnrealCanvasStillState WebpState = EUnrealCanvasStillState::None;
	TestEqual(TEXT("a converted undecodable thumbnail resolves to the conversion"),
		Cache.FindStillImage(TEXT("canvas"), TEXT("node"), TEXT("v-webp"), &WebpState), Converted);
	TestTrue(TEXT("and reports itself ready"), WebpState == EUnrealCanvasStillState::Ready);

	WriteEntry(Root, TEXT("v-none"), FString());
	TestTrue(TEXT("an entry with no thumbnail resolves to nothing"),
		Cache.FindStillImage(TEXT("canvas"), TEXT("node"), TEXT("v-none")).IsEmpty());

	TestTrue(TEXT("a version with no cache entry resolves to nothing"),
		Cache.FindStillImage(TEXT("canvas"), TEXT("node"), TEXT("v-absent")).IsEmpty());

	FUnrealCanvasResultCache Unconfigured;
	TestTrue(TEXT("no storage roots resolves to nothing"),
		Unconfigured.FindStillImage(TEXT("canvas"), TEXT("node"), TEXT("v-jpeg")).IsEmpty());

	IFileManager::Get().DeleteDirectory(*Root, false, true);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
