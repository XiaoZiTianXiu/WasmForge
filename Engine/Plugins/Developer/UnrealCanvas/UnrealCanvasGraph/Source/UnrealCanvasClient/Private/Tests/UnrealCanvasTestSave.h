// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if WITH_DEV_AUTOMATION_TESTS

#include "CoreMinimal.h"
#include "UnrealCanvasBoardContainer.h"
#include "UnrealCanvasBoardDoc.h"

/**
 * Synchronous adapters for the document write path, for tests whose containers finish inline.
 *
 * IUnrealCanvasBoardContainer::WriteDocument and FUnrealCanvasBoardDoc::Save report through a completion,
 * because one backend PUTs the document to the server over HTTP. Every container a test uses --
 * the in-memory doubles, the real file container -- completes before it returns, so a test can still
 * assert on the spot.
 *
 * These helpers make that assumption explicit and, more importantly, *check* it: a completion that
 * never fired is reported as a failure naming the cause, instead of a test passing because nothing
 * happened. Silent no-ops are the failure mode of adapting an async API to a sync assertion.
 *
 * Shared in a header for the same reason as UnrealCanvasTestFlags: unity builds fold this module's test
 * files into one translation unit, so a per-file copy of a helper is a redefinition error.
 */
namespace UnrealCanvasTest
{
	/** Runs Save and reports its outcome, failing if the container did not complete inline. */
	inline bool SaveNow(FUnrealCanvasBoardDoc& Doc, FText& OutError)
	{
		bool bFired = false;
		bool bSucceeded = false;

		Doc.Save([&bFired, &bSucceeded, &OutError](bool bSuccess, const FText& Error)
			{
				bFired = true;
				bSucceeded = bSuccess;
				OutError = Error;
			});

		if (!bFired)
		{
			OutError = NSLOCTEXT("UnrealCanvasTest", "SaveNeverCompleted",
				"Save did not complete inline: this container writes asynchronously, so the test has to wait for it rather than using SaveNow.");
			return false;
		}

		return bSucceeded;
	}

	/** Same, one level down: a direct container write. */
	inline bool WriteNow(IUnrealCanvasBoardContainer& Container, const FString& Json, FText& OutError)
	{
		bool bFired = false;
		bool bSucceeded = false;

		Container.WriteDocument(Json, [&bFired, &bSucceeded, &OutError](bool bSuccess, const FText& Error)
			{
				bFired = true;
				bSucceeded = bSuccess;
				OutError = Error;
			});

		if (!bFired)
		{
			OutError = NSLOCTEXT("UnrealCanvasTest", "WriteNeverCompleted",
				"WriteDocument did not complete inline: this container writes asynchronously, so the test has to wait for it rather than using WriteNow.");
			return false;
		}

		return bSucceeded;
	}
}

#endif // WITH_DEV_AUTOMATION_TESTS
