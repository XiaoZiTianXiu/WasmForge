// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasTmvCache.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "HAL/FileManager.h"
#include "UnrealCanvasTestFlags.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"

namespace UnrealCanvasTmvCacheTest
{
	/** A file of unique bytes, so its key collides with nothing already in the cache. */
	FString WriteUnique(const FString& Name, const FString& Content)
	{
		const FString Path = FPaths::Combine(FPaths::AutomationTransientDir(), TEXT("UnrealCanvasTmvCache"), Name);
		FFileHelper::SaveStringToFile(Content, *Path);
		return Path;
	}

	void Delete(const FString& Path)
	{
		IFileManager::Get().Delete(*Path, /*RequireExists*/ false, /*EvenReadOnly*/ true, /*Quiet*/ true);
	}
}

/**
 * The cache's keys and its done marker. Not a transcode: that needs a decoder and minutes, and what
 * breaks quietly is which file a TMV is found under, and whether a half-written one counts as ready.
 */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnrealCanvasTmvCacheKeyTest, "UnrealCanvas.TmvCache.Keys", UnrealCanvasTest::Flags)

bool FUnrealCanvasTmvCacheKeyTest::RunTest(const FString& Parameters)
{
	using namespace UnrealCanvasTmvCacheTest;

	TestTrue(TEXT("a .tmv is a TMV"), FUnrealCanvasTmvCache::IsTmv(TEXT("D:/x/clip.TMV")));
	TestFalse(TEXT("an .mp4 is not"), FUnrealCanvasTmvCache::IsTmv(TEXT("D:/x/clip.mp4")));
	TestEqual(TEXT("no file, no TMV path"), FUnrealCanvasTmvCache::TmvPathFor(TEXT("D:/nowhere/missing.mp4")), FString());

	const FString Bytes = FGuid::NewGuid().ToString();
	const FString A = WriteUnique(TEXT("one/clip.mp4"), Bytes);
	const FString B = WriteUnique(TEXT("two/copy.mp4"), Bytes);
	const FString Other = WriteUnique(TEXT("one/other.mp4"), FGuid::NewGuid().ToString());

	const FString TmvA = FUnrealCanvasTmvCache::TmvPathFor(A);
	TestFalse(TEXT("a readable file has a TMV path"), TmvA.IsEmpty());
	TestEqual(TEXT("the same bytes at another path share it"), FUnrealCanvasTmvCache::TmvPathFor(B), TmvA);
	TestNotEqual(TEXT("other bytes do not"), FUnrealCanvasTmvCache::TmvPathFor(Other), TmvA);

	// A TMV with no done marker may be the remains of an encode the editor did not live to finish.
	FFileHelper::SaveStringToFile(TEXT("not really a tmv"), *TmvA);
	TestEqual(TEXT("a TMV without its done marker is not ready"), FUnrealCanvasTmvCache::FindReady(A), FString());

	// Found once finished; FindReady caches the answer, so the copy's query is a second path to it.
	const FString Done = TmvA + TEXT(".done");
	FFileHelper::SaveStringToFile(FString(), *Done);
	TestEqual(TEXT("a finished TMV is found"), FUnrealCanvasTmvCache::FindReady(B), TmvA);
	TestEqual(TEXT("and reads as ready"), FUnrealCanvasTmvCache::GetState(A), FUnrealCanvasTmvCache::EState::Ready);

	// One that would not play is dropped, file and marker, and is not found again.
	FUnrealCanvasTmvCache::Invalidate(A);
	TestFalse(TEXT("invalidate deletes the TMV"), FPaths::FileExists(TmvA));
	TestFalse(TEXT("and its done marker"), FPaths::FileExists(Done));
	TestEqual(TEXT("and it is no longer found"), FUnrealCanvasTmvCache::FindReady(A), FString());
	TestEqual(TEXT("and reads as failed"), FUnrealCanvasTmvCache::GetState(A), FUnrealCanvasTmvCache::EState::Failed);

	Delete(A);
	Delete(B);
	Delete(Other);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
