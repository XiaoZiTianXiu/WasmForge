// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasBlobHash.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformMisc.h"
#include "UnrealCanvasExternalNames.h"
#include "UnrealCanvasFileTypes.h"
#include "UnrealCanvasNodeResult.h"
#include "UnrealCanvasResultCache.h"
#include "UnrealCanvasTestFlags.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

/**
 * The content hash of a result artifact.
 *
 * This is the one value in the 3D path where being wrong is worse than being empty. An empty hash
 * means "no native view for this node" -- visible, explicable, harmless. A *wrong* hash names some
 * other artifact's entry in a cache shared by every editor and every user on this project, so the
 * viewer mounts the wrong mesh and presents it with no hint that anything happened. So the unit
 * tests below are mostly about refusal, and the corpus sweep at the end measures coverage rather
 * than asserting it: how many of the meshes and splats actually on this disk can be addressed at
 * all is a fact about the corpus, and it is the number that decides whether the viewer is worth
 * building the way it is being built.
 */
namespace UnrealCanvasBlobHashTest
{
	const TCHAR* HashA = TEXT("67a659c81ee0f4e3649e10ec5bf1343fddf2a3531d84808b280406287c0aa173");
	const TCHAR* HashB = TEXT("0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef");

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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasBlobHashShapeTest, "UnrealCanvas.BlobHash.Shape", UnrealCanvasTest::Flags)

bool FUnrealCanvasBlobHashShapeTest::RunTest(const FString& Parameters)
{
	using namespace UnrealCanvasBlobHashTest;

	TestTrue(TEXT("64 lowercase hex is a content hash"), UnrealCanvasBlobHash::IsContentHash(HashA));
	TestFalse(TEXT("63 characters is not"), UnrealCanvasBlobHash::IsContentHash(FString(HashA).LeftChop(1)));
	TestFalse(TEXT("65 characters is not"), UnrealCanvasBlobHash::IsContentHash(FString(HashA) + TEXT("a")));
	TestFalse(TEXT("empty is not"), UnrealCanvasBlobHash::IsContentHash(FString()));

	// Uppercase is refused rather than folded. The hash becomes a directory name under <ConversionCacheMountRoot>,
	// and accepting both spellings would convert the same artifact twice under two package paths --
	// which is the exact cost the cache exists to avoid.
	TestFalse(TEXT("uppercase hex is refused"), UnrealCanvasBlobHash::IsContentHash(FString(HashA).ToUpper()));

	// A UUID is 32 hex + 4 dashes and turns up in these paths constantly (canvas ids, node ids,
	// version ids). Nothing about it should read as a hash.
	TestFalse(TEXT("a uuid is not a content hash"),
		UnrealCanvasBlobHash::IsContentHash(TEXT("d4858f6d-1a2b-4c3d-8e9f-0a1b2c3d4e5f")));

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasBlobHashPathTest, "UnrealCanvas.BlobHash.Path", UnrealCanvasTest::Flags)

bool FUnrealCanvasBlobHashPathTest::RunTest(const FString& Parameters)
{
	using namespace UnrealCanvasBlobHashTest;

	// The blob layout, as the server writes it: two fan-out levels, then the full hash, then the
	// original file name. The hash is the file's parent directory and nothing else in the path is one.
	const FString Blob = FString::Printf(
		TEXT("C:/Users/someone/AppData/Roaming/%s/projects/_default/blobs/67/a6/%s/output.glb"),
		UE::UnrealCanvas::ExternalNames::DesktopAppId, HashA);
	TestEqual(TEXT("a blob path yields its parent directory"), UnrealCanvasBlobHash::FromBlobPath(Blob), FString(HashA));

	// Same path as Windows spells it. These arrive from three writers with two conventions, and a
	// separator is not a reason to fail to recognise a blob.
	TestEqual(TEXT("backslashes resolve identically"),
		UnrealCanvasBlobHash::FromBlobPath(Blob.Replace(TEXT("/"), TEXT("\\"))), FString(HashA));

	// Mixed, which is what FPaths::Combine on a document-supplied path actually produces.
	TestEqual(TEXT("mixed separators resolve identically"),
		UnrealCanvasBlobHash::FromBlobPath(FString::Printf(TEXT("C:\\root\\blobs\\67\\a6\\%s/output.glb"), HashA)),
		FString(HashA));

	// The index tree: this is where every mesh and splat on this machine actually sits, and it carries
	// no hash at all. Answering anything here would be inventing one.
	TestEqual(TEXT("an index-tree path yields nothing"),
		UnrealCanvasBlobHash::FromBlobPath(TEXT("C:/root/index/canvas-1/node-1/v1/output.ply")), FString());

	// A staging upload, likewise: it is blob-addressed only once its node runs.
	TestEqual(TEXT("an uploads path yields nothing"),
		UnrealCanvasBlobHash::FromBlobPath(FString::Printf(TEXT("C:/root/%s/photo.png"),
			UE::UnrealCanvas::ExternalNames::AppDataUploadsFolderName)), FString());

	TestEqual(TEXT("a bare file name yields nothing"), UnrealCanvasBlobHash::FromBlobPath(TEXT("output.glb")), FString());
	TestEqual(TEXT("empty yields nothing"), UnrealCanvasBlobHash::FromBlobPath(FString()), FString());

	// The hash directory must be the *parent*. A path that ends at the hash directory names a folder,
	// not an artifact, and the segment before it is a fan-out stub.
	TestEqual(TEXT("a path ending at the hash directory yields nothing"),
		UnrealCanvasBlobHash::FromBlobPath(FString::Printf(TEXT("C:/root/blobs/67/a6/%s"), HashA)), FString());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasBlobHashMetadataTest, "UnrealCanvas.BlobHash.Metadata", UnrealCanvasTest::Flags)

bool FUnrealCanvasBlobHashMetadataTest::RunTest(const FString& Parameters)
{
	using namespace UnrealCanvasBlobHashTest;

	{
		const TSharedPtr<FJsonObject> One = ParseObject(*this, *FString::Printf(
			TEXT(R"JSON({ "_contentHashes": { "artifact-1": "%s" } })JSON"), HashA));
		TestEqual(TEXT("a single hash answers"), UnrealCanvasBlobHash::FromMetadata(One), FString(HashA));
	}

	{
		// The same artifact recorded under several ids -- one distinct value, so there is no ambiguity
		// to refuse.
		const TSharedPtr<FJsonObject> Repeated = ParseObject(*this, *FString::Printf(
			TEXT(R"JSON({ "_contentHashes": { "a": "%s", "b": "%s" } })JSON"), HashA, HashA));
		TestEqual(TEXT("the same hash under two keys still answers"), UnrealCanvasBlobHash::FromMetadata(Repeated), FString(HashA));
	}

	{
		// Two artifacts, no per-file key to tell them apart. This is the case the whole design turns
		// on: picking either one would be a coin flip that shows a real asset, confidently, and wrong.
		const TSharedPtr<FJsonObject> Two = ParseObject(*this, *FString::Printf(
			TEXT(R"JSON({ "_contentHashes": { "a": "%s", "b": "%s" } })JSON"), HashA, HashB));
		TestEqual(TEXT("two distinct hashes refuse"), UnrealCanvasBlobHash::FromMetadata(Two), FString());
	}

	{
		// A malformed sibling says nothing about a good entry -- matching the web's filter rather than
		// its own refusal path.
		const TSharedPtr<FJsonObject> Mixed = ParseObject(*this, *FString::Printf(
			TEXT(R"JSON({ "_contentHashes": { "a": "%s", "b": "not-a-hash", "c": 7, "d": null } })JSON"), HashA));
		TestEqual(TEXT("malformed siblings are skipped, not fatal"), UnrealCanvasBlobHash::FromMetadata(Mixed), FString(HashA));
	}

	{
		const TSharedPtr<FJsonObject> Absent = ParseObject(*this, TEXT(R"JSON({ "text": "hello" })JSON"));
		TestEqual(TEXT("no table yields nothing"), UnrealCanvasBlobHash::FromMetadata(Absent), FString());
	}

	{
		const TSharedPtr<FJsonObject> WrongType = ParseObject(*this, TEXT(R"JSON({ "_contentHashes": "nope" })JSON"));
		TestEqual(TEXT("a non-object table yields nothing"), UnrealCanvasBlobHash::FromMetadata(WrongType), FString());
	}

	TestEqual(TEXT("a null metadata object yields nothing"), UnrealCanvasBlobHash::FromMetadata(nullptr), FString());

	// Precedence: the path is a fact about this file, the metadata table is a fact about the version.
	// When they disagree the file wins, because the table's key is an artifact id nothing here can map.
	const FString Blob = FString::Printf(TEXT("C:/root/blobs/67/a6/%s/output.glb"), HashA);
	TestEqual(TEXT("the path wins over the metadata table"), UnrealCanvasBlobHash::DeriveArtifactHash(Blob, HashB), FString(HashA));
	TestEqual(TEXT("the table answers when the path cannot"),
		UnrealCanvasBlobHash::DeriveArtifactHash(TEXT("C:/root/index/c/n/v/output.ply"), HashB), FString(HashB));
	TestEqual(TEXT("a malformed table value is not passed through"),
		UnrealCanvasBlobHash::DeriveArtifactHash(TEXT("C:/root/index/c/n/v/output.ply"), TEXT("garbage")), FString());
	TestEqual(TEXT("nothing in, nothing out"), UnrealCanvasBlobHash::DeriveArtifactHash(FString(), FString()), FString());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasBlobHashContentsTest, "UnrealCanvas.BlobHash.Contents", UnrealCanvasTest::Flags)

bool FUnrealCanvasBlobHashContentsTest::RunTest(const FString& Parameters)
{
	const FString Root = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("UnrealCanvasTests"), TEXT("blob-hash-contents"));
	IFileManager::Get().DeleteDirectory(*Root, /*bRequireExists*/ false, /*bTree*/ true);

	auto WriteBytes = [&Root](const TCHAR* Name, const TArray<uint8>& Bytes)
	{
		// Bytes, not FFileHelper::SaveStringToFile -- that picks an encoding, and an encoding decision is
		// exactly what must not sit between "the file" and "the hash of the file". A BOM would produce a
		// perfectly stable hash of the wrong bytes.
		const FString Path = FPaths::Combine(Root, Name);
		FFileHelper::SaveArrayToFile(Bytes, *Path);
		return Path;
	};

	auto Write = [&WriteBytes](const TCHAR* Name, const ANSICHAR* Contents)
	{
		TArray<uint8> Bytes;
		Bytes.Append(reinterpret_cast<const uint8*>(Contents), FCStringAnsi::Strlen(Contents));
		return WriteBytes(Name, Bytes);
	};

	auto Repeated = [&WriteBytes](const TCHAR* Name, const int32 Count)
	{
		TArray<uint8> Bytes;
		Bytes.Init(0x61 /* 'a' */, Count);
		return WriteBytes(Name, Bytes);
	};

	/**
	 * THE assertions in this file, and the reason a vendored digest is defensible at all.
	 *
	 * UnrealCanvasClient computes SHA-256 itself (see the note in UnrealCanvasBlobHash.cpp: the engine's platform API
	 * is a `check(false)` stub on Windows, and its only real implementation is inside a platform-gated
	 * OpenSSL this module deliberately does not take). Vendored crypto is only as trustworthy as its
	 * oracle, so these are the published FIPS 180-4 vectors -- the same constants Node's `crypto` and the
	 * browser's WebCrypto produce, which is what the web's `sha256Hex` is built on. Agreement here is
	 * exactly the claim the port makes: both clients address one <ConversionCacheMountRoot> entry per artifact.
	 *
	 * Chosen to walk the implementation rather than to look thorough. Each one is a distinct branch:
	 */
	const FString Abc = Write(TEXT("abc.glb"), "abc");
	TestEqual(TEXT("the standard vector for \"abc\""),
		UnrealCanvasBlobHash::FromFileContents(Abc),
		FString(TEXT("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad")));

	// Empty is a real artifact state, not a curiosity: a provider that returns a zero-byte result should
	// address like anything else rather than fall into the "no hash" path and lose its viewer.
	TestEqual(TEXT("the standard vector for the empty input"),
		UnrealCanvasBlobHash::FromFileContents(Write(TEXT("empty.glb"), "")),
		FString(TEXT("e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855")));

	// 56 bytes: one byte of padding fits, the 8-byte length does not, so the padding SPILLS into a second
	// block. The single easiest thing to get wrong, and it fails silently -- a stable, plausible, wrong hash.
	TestEqual(TEXT("the standard vector whose padding spills into a second block"),
		UnrealCanvasBlobHash::FromFileContents(
			Write(TEXT("spill.glb"), "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq")),
		FString(TEXT("248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1")));

	// Exactly one block, so the whole final block is padding. The other off-by-one.
	TestEqual(TEXT("an exact 64-byte block"), UnrealCanvasBlobHash::FromFileContents(Repeated(TEXT("block.glb"), 64)),
		FString(TEXT("ffe054fe7ae0cb6dc65c3af9b61d5209f439851db43d0ba5997337df154668eb")));

	// The million-'a' vector: 15,625 compressions, which is the only assertion here that would catch a
	// message-schedule or state-carry bug that happens to be benign on short inputs.
	TestEqual(TEXT("the standard million-character vector"),
		UnrealCanvasBlobHash::FromFileContents(Repeated(TEXT("million.glb"), 1000000)),
		FString(TEXT("cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0")));

	// Past the 1 MB read buffer, so `Update` is called several times with a block-aligned tail each time.
	// A digest that only ever sees one chunk never exercises its own resumption. Golden from Node's
	// crypto -- the web's oracle, computed over 3,000,000 * 'a'.
	TestEqual(TEXT("a file larger than the read buffer hashes across chunks"),
		UnrealCanvasBlobHash::FromFileContents(Repeated(TEXT("chunked.glb"), 3000000)),
		FString(TEXT("2a152c894398719c0570f83fac34ac03a0f6e8e474b995c2403aa5434f7b9dd4")));

	// Content-addressed, not path-addressed. The same mesh downloaded twice into two `_downloads/<uuid>`
	// names is the ordinary case on a Canvas-native run, and it has to converge on one cache entry --
	// otherwise the fallback would convert the same asset once per run, which is worse than the gap it
	// closes.
	TestEqual(TEXT("the same bytes under a different name give the same hash"),
		UnrealCanvasBlobHash::FromFileContents(Write(TEXT("copy-of-abc.glb"), "abc")),
		UnrealCanvasBlobHash::FromFileContents(Abc));

	TestNotEqual(TEXT("different bytes give a different hash"),
		UnrealCanvasBlobHash::FromFileContents(Write(TEXT("abd.glb"), "abd")), UnrealCanvasBlobHash::FromFileContents(Abc));

	// Whatever comes back is a content hash by the same predicate every other source answers to, so a
	// caller never has to ask which source produced the value it is holding.
	TestTrue(TEXT("the result is a content hash by the shared rule"), UnrealCanvasBlobHash::IsContentHash(UnrealCanvasBlobHash::FromFileContents(Abc)));

	// The refusals. A path that has not landed yet is the common one -- `FromOutputValue` runs over
	// values that may name a file on a machine this one cannot see -- and it must degrade to "no hash"
	// rather than to a hash of nothing.
	TestEqual(TEXT("a missing file yields nothing"),
		UnrealCanvasBlobHash::FromFileContents(FPaths::Combine(Root, TEXT("never-written.glb"))), FString());
	TestEqual(TEXT("a directory yields nothing"), UnrealCanvasBlobHash::FromFileContents(Root), FString());
	TestEqual(TEXT("an empty path yields nothing"), UnrealCanvasBlobHash::FromFileContents(FString()), FString());

	// The 512 MB cap is asserted by the comment in UnrealCanvasBlobHash.cpp rather than here: writing a
	// half-gigabyte file per test run costs more than the branch is worth, and the branch it guards is
	// "return empty", which the refusals above already cover the shape of.

	IFileManager::Get().DeleteDirectory(*Root, /*bRequireExists*/ false, /*bTree*/ true);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasNodeResultHashTest, "UnrealCanvas.BlobHash.NodeResult", UnrealCanvasTest::Flags)

bool FUnrealCanvasNodeResultHashTest::RunTest(const FString& Parameters)
{
	using namespace UnrealCanvasBlobHashTest;

	// The wiring: a result carries the hash of the file it chose, so a viewer never has to re-derive
	// it -- and never has to guess which of a version's files the table was talking about.
	{
		const TSharedPtr<FJsonObject> Node = ParseObject(*this, *FString::Printf(TEXT(R"JSON({
			"id": "node-1", "_activeVersionId": "v1",
			"versions": [ { "id": "v1", "type": "generation", "metadata": {
				"_contentHashes": { "artifact-1": "%s" },
				"_outputValues": { "Mesh": "C:/root/index/canvas-1/node-1/v1/output.glb" } } } ]
		})JSON"), HashA));

		const FUnrealCanvasNodeResult Result = FUnrealCanvasNodeResult::FromNodeJson(Node);
		TestEqual(TEXT("the mesh is the primary file"), Result.Kind, EUnrealCanvasMediaKind::Mesh);
		TestEqual(TEXT("an index-tree mesh is addressed from the metadata table"), Result.ContentHash, FString(HashA));
	}

	// Two artifacts and no per-file key: the result resolves and paints, and simply has no cache
	// address. That combination is deliberate -- the node is not broken, it just cannot be converted.
	{
		const TSharedPtr<FJsonObject> Node = ParseObject(*this, *FString::Printf(TEXT(R"JSON({
			"id": "node-1", "_activeVersionId": "v1",
			"versions": [ { "id": "v1", "type": "generation", "metadata": {
				"_contentHashes": { "a": "%s", "b": "%s" },
				"_outputValues": { "Mesh": "C:/root/index/canvas-1/node-1/v1/output.glb" } } } ]
		})JSON"), HashA, HashB));

		const FUnrealCanvasNodeResult Result = FUnrealCanvasNodeResult::FromNodeJson(Node);
		TestTrue(TEXT("an ambiguous version still resolves its file"), Result.HasPreviewableFile());
		TestEqual(TEXT("...and refuses to name a cache entry"), Result.ContentHash, FString());
	}

	// A blob-addressed result needs no table at all.
	{
		const TSharedPtr<FJsonObject> Node = ParseObject(*this, *FString::Printf(TEXT(R"JSON({
			"id": "node-1", "_activeVersionId": "v1",
			"versions": [ { "id": "v1", "type": "generation", "metadata": {
				"_outputValues": { "Mesh": "C:/root/blobs/67/a6/%s/output.glb" } } } ]
		})JSON"), HashA));

		const FUnrealCanvasNodeResult Result = FUnrealCanvasNodeResult::FromNodeJson(Node);
		TestEqual(TEXT("a blob path addresses itself"), Result.ContentHash, FString(HashA));
	}

	// A node with no result has nothing to address, and a text node is not an artifact.
	{
		const TSharedPtr<FJsonObject> Node = ParseObject(*this, TEXT(R"JSON({
			"id": "node-1", "params": { "prompt": "a red car" }
		})JSON"));

		const FUnrealCanvasNodeResult Result = FUnrealCanvasNodeResult::FromNodeJson(Node);
		TestEqual(TEXT("a text node has no content hash"), Result.ContentHash, FString());
		TestEqual(TEXT("...and is still text"), Result.Kind, EUnrealCanvasMediaKind::Text);
	}

	// The re-derivation rule, which is why the hash lives in SelectPrimaryFile rather than in
	// FromNodeJson: Resolve replaces the file list from the cache, and a hash left over from the
	// document's own answer would then describe a file the result no longer shows.
	{
		const FString Root = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("UnrealCanvasTests"), TEXT("blob-hash-root"));
		IFileManager::Get().DeleteDirectory(*Root, /*bRequireExists*/ false, /*bTree*/ true);

		const FString BlobDir = FPaths::Combine(Root, TEXT("blobs"), TEXT("67"), TEXT("a6"), HashA);
		const FString BlobFile = FPaths::Combine(BlobDir, TEXT("output.glb"));
		FFileHelper::SaveStringToFile(TEXT("glb"), *BlobFile);

		// The document names the same bytes on someone else's machine. Re-basing finds them here --
		// and the hash must survive that, because the path it came from is not the path being shown.
		const TSharedPtr<FJsonObject> Node = ParseObject(*this, *FString::Printf(TEXT(R"JSON({
			"id": "node-1", "_activeVersionId": "v1",
			"versions": [ { "id": "v1", "type": "generation", "metadata": {
				"_outputValues": { "Mesh": "D:/some/other/machine/blobs/67/a6/%s/output.glb" } } } ]
		})JSON"), HashA));

		FUnrealCanvasResultCache Cache;
		Cache.SetRoots({Root});

		const FUnrealCanvasNodeResult Result = FUnrealCanvasNodeResult::Resolve(Node, TEXT("canvas-1"), Cache);
		TestEqual(TEXT("re-basing finds the local blob"), Result.PrimaryFile, BlobFile);
		TestEqual(TEXT("...and the hash describes the file being shown"), Result.ContentHash, FString(HashA));

		IFileManager::Get().DeleteDirectory(*Root, /*bRequireExists*/ false, /*bTree*/ true);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasBlobHashCorpusTest, "UnrealCanvas.BlobHash.RealCorpus", UnrealCanvasTest::Flags)

bool FUnrealCanvasBlobHashCorpusTest::RunTest(const FString& Parameters)
{
	// The question the fixtures cannot answer, and the one the viewer's design rests on: of the meshes
	// and splats that actually exist on this disk, how many can be addressed in the conversion cache?
	// A viewer built on a hash that is usually absent would be a viewer that usually shows an
	// explanatory message, which is not what was asked for.
	const FString StorageRoot = FPlatformMisc::GetEnvironmentVariable(TEXT("UNREALCANVAS_STORAGE_ROOT"));
	if (StorageRoot.IsEmpty())
	{
		AddInfo(TEXT("SKIP: set UNREALCANVAS_STORAGE_ROOT to a Unreal Canvas storage root to measure hash coverage."));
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

	int32 ThreeD = 0;
	int32 ThreeDOnDisk = 0;
	int32 Addressable = 0;
	int32 FromPath = 0;
	int32 FromTable = 0;
	int32 NoHash = 0;
	int32 NoHashAmbiguous = 0;
	TMap<FString, int32> AddressableByExtension;
	TMap<FString, int32> UnaddressableByExtension;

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

			const FUnrealCanvasNodeResult Result = FUnrealCanvasNodeResult::Resolve(*NodeObject, CanvasId, Cache);
			if (Result.Kind != EUnrealCanvasMediaKind::Mesh && Result.Kind != EUnrealCanvasMediaKind::Splat)
			{
				continue;
			}

			++ThreeD;

			// This is this code's fault if it is wrong, so it fails rather than counts: a hash on the
			// context has to be a hash.
			if (!Result.ContentHash.IsEmpty() && !UnrealCanvasBlobHash::IsContentHash(Result.ContentHash))
			{
				AddError(FString::Printf(TEXT("%s: result carries '%s', which is not a content hash"),
					*File, *Result.ContentHash));
			}

			const FString Extension = UnrealCanvasFileTypes::GetExtension(Result.PrimaryFile);
			const bool bOnDisk = FPaths::FileExists(Result.PrimaryFile);
			if (bOnDisk)
			{
				++ThreeDOnDisk;
			}

			if (Result.ContentHash.IsEmpty())
			{
				++NoHash;
				if (bOnDisk)
				{
					UnaddressableByExtension.FindOrAdd(Extension)++;
				}

				// Separated because the two causes have different fixes. Ambiguous means the version
				// produced several artifacts and the table has no per-file key -- a persistence-format
				// question. The remainder simply has no table, which a re-run fills in.
				const FUnrealCanvasNodeResult Document = FUnrealCanvasNodeResult::FromNodeJson(*NodeObject);
				if (Document.MetadataContentHash.IsEmpty())
				{
					const TSharedPtr<FJsonObject>* Version = nullptr;
					const TArray<TSharedPtr<FJsonValue>>* Versions = nullptr;
					if ((*NodeObject)->TryGetArrayField(TEXT("versions"), Versions) && Versions
						&& Versions->IsValidIndex(Result.VersionIndex)
						&& (*Versions)[Result.VersionIndex]->TryGetObject(Version) && Version)
					{
						const TSharedPtr<FJsonObject>* Metadata = nullptr;
						if ((*Version)->TryGetObjectField(TEXT("metadata"), Metadata) && Metadata && Metadata->IsValid())
						{
							const TSharedPtr<FJsonObject>* Table = nullptr;
							if ((*Metadata)->TryGetObjectField(TEXT("_contentHashes"), Table) && Table && Table->IsValid()
								&& (*Table)->Values.Num() > 1)
							{
								++NoHashAmbiguous;
							}
						}
					}
				}
			}
			else
			{
				++Addressable;
				if (bOnDisk)
				{
					AddressableByExtension.FindOrAdd(Extension)++;
				}

				if (!UnrealCanvasBlobHash::FromBlobPath(Result.PrimaryFile).IsEmpty())
				{
					++FromPath;
				}
				else
				{
					++FromTable;
				}
			}
		}
	}

	AddInfo(FString::Printf(
		TEXT("corpus: %d canvases -- %d mesh/splat results, %d with bytes on this disk"),
		CanvasFiles.Num(), ThreeD, ThreeDOnDisk));
	AddInfo(FString::Printf(
		TEXT("addressable: %d can name a cache entry (%d from a blob path, %d from the version's _contentHashes)"),
		Addressable, FromPath, FromTable));
	AddInfo(FString::Printf(
		TEXT("unaddressable: %d cannot -- %d because the version produced several artifacts with no per-file key, %d because the version records no hash at all"),
		NoHash, NoHashAmbiguous, NoHash - NoHashAmbiguous));

	AddressableByExtension.KeySort([](const FString& A, const FString& B) { return A < B; });
	for (const TPair<FString, int32>& Pair : AddressableByExtension)
	{
		const int32 Unaddressable = UnaddressableByExtension.FindRef(Pair.Key);
		AddInfo(FString::Printf(TEXT("  .%s on disk: %d addressable, %d not"), *Pair.Key, Pair.Value, Unaddressable));
	}
	for (const TPair<FString, int32>& Pair : UnaddressableByExtension)
	{
		if (!AddressableByExtension.Contains(Pair.Key))
		{
			AddInfo(FString::Printf(TEXT("  .%s on disk: 0 addressable, %d not"), *Pair.Key, Pair.Value));
		}
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
