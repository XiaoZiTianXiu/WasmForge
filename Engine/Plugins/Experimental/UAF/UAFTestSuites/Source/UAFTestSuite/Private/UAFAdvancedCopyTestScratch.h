// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Misc/Paths.h"

class FAutomationTestBase;

/**
 * Where the Advanced Copy and move/reload tests of this module work. The fixtures under /UAFTestSuites/AdvancedCopy are the
 * subject of every test, renamed and moved in place: a copy of them would only prove something about the copy. What makes that
 * safe on any workspace is a snapshot the test takes itself under <Project>/Saved/ (bytes plus the list of read-only files) and
 * restores on the way out, or at the start of the next run after an interruption; nothing prepared on a machine is assumed.
 * Copies go to a sub-folder of the fixture folder and are removed again.
 */
namespace UE::UAF::AdvancedCopy::Scratch
{
	/** The checked-in fixtures: ControlRigTest plus the user-defined enums and structs it is typed with. */
	inline const TCHAR* FixtureRoot = TEXT("/UAFTestSuites/AdvancedCopy");
	/** Where the copy tests copy to. Emptied before and after each test. */
	inline const TCHAR* CopyTargetRoot = TEXT("/UAFTestSuites/AdvancedCopy/Foo");
	/** Where the move/reload test moves the enums to. Removed by the restore. */
	inline const TCHAR* MoveTargetRoot = TEXT("/UAFTestSuites/AdvancedCopy/Moved");

	/** Where the snapshot of the fixture folder lives between SnapshotFixtures and RestoreFixtures. */
	inline FString FixtureSnapshotDir()
	{
		return FPaths::ProjectSavedDir() / TEXT("AdvancedCopyTests/UAFFixtureSnapshot/");
	}
}

namespace UE::UAF::AdvancedCopy::Tests
{
	// Defined in UAFAdvancedCopyFixtureTests.cpp and shared with UAFMoveReloadTests.cpp.

	/** Runs Advanced Copy of the given packages into TargetPath with the registered customizations, forcing the save. */
	void RunAdvancedCopyWithSave(const TArray<FName>& InputPackageNames, const FString& TargetPath);

	/**
	 * Unloads and purges every resident package under the fixture tree that can be unloaded: RigVM hosts first, then the user
	 * defined types. The transaction buffer is reset. Nothing is deleted from disk.
	 */
	void UnloadResidentTestPackages(FAutomationTestBase& Test);

	/** Unloads and deletes everything under TargetPath (a sub-folder of the fixture folder), purging resident RigVM hosts first. */
	void CleanupCopyTarget(FAutomationTestBase& Test, const FString& TargetPath);

	/**
	 * Gets the fixtures ready to be renamed or moved: restores the snapshot an interrupted run left, checks that every fixture is
	 * present (an error otherwise; this change ships them), snapshots the fixture folder to FixtureSnapshotDir() with the list of
	 * read-only files, and makes the files writable (the tests rename without source control). False with an error when that fails.
	 */
	bool SnapshotFixtures(FAutomationTestBase& Test);

	/**
	 * Puts the fixture folder back from the snapshot: resident packages released as far as they can be, every file under the
	 * folder replaced by the snapshot (which removes copies and moved files too), read-only flags back, snapshot removed. Every
	 * step is checked; on a failure the snapshot is kept and an error reported. False when there is no snapshot.
	 */
	bool RestoreFixtures(FAutomationTestBase& Test);
}
