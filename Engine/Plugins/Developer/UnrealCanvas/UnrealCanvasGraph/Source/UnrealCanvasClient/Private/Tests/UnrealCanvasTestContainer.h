// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if WITH_DEV_AUTOMATION_TESTS

#include "CoreMinimal.h"
#include "UnrealCanvasBoardContainer.h"

namespace UnrealCanvasTest
{
	/**
	 * A canvas container over an in-memory string: the document backend for tests that must not touch
	 * a disk.
	 *
	 * `FUnrealCanvasBoardDoc` takes a container rather than a path precisely so the storage backend can be
	 * swapped, and this is the swap tests want -- a fixture typed into the test file, a write that
	 * lands in a member instead of in the user's storage root, and a read that cannot fail for
	 * environmental reasons and so cannot make a failure ambiguous.
	 *
	 * Here rather than per test file because there were **five** copies of it, one per suite, each
	 * differing only in the canvas id and display name it hardcoded. They did not collide the way the
	 * duplicated JSON helpers did (each sat in its own named namespace, so the unity build had no
	 * objection) which is exactly why they multiplied unnoticed -- nothing was going to stop a sixth.
	 * The ids and names that differed are constructor arguments, since they were configuration rather
	 * than five different behaviours.
	 */
	class FMemoryContainer final : public IUnrealCanvasBoardContainer
	{
	public:
		explicit FMemoryContainer(
			FString InJson,
			FString InCanvasId = TEXT("test-canvas"),
			FString InDisplayName = TEXT("Test Canvas"))
			: Json(MoveTemp(InJson))
			, CanvasId(MoveTemp(InCanvasId))
			, DisplayName(MoveTemp(InDisplayName))
		{
		}

		virtual FString GetCanvasId() const override { return CanvasId; }
		virtual FString GetDisplayName() const override { return DisplayName; }
		virtual bool Exists() const override { return true; }

		virtual bool ReadDocument(FString& OutJson, FText& OutError) const override
		{
			OutJson = Json;
			return true;
		}

		virtual void WriteDocument(const FString& InJson, FOnWriteComplete OnDone) override
		{
			Json = InJson;
			++WriteCount;
			OnDone(true, FText::GetEmpty());
		}

		/** The document as it stands. Public because asserting on what was written is the point. */
		FString Json;

		FString CanvasId;
		FString DisplayName;

		/**
		 * How many times the document has been written.
		 *
		 * Counted always, not only where a test asks for it: "did that edit save once, twice or not at
		 * all?" is the assertion a save path most needs and the one a container that merely stores the
		 * last write cannot answer -- a coalesced double-save and a single save leave identical JSON.
		 */
		int32 WriteCount = 0;
	};
}

#endif // WITH_DEV_AUTOMATION_TESTS
