// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

class AActor;
class ULevelSnapshotFilter;
class ULevelSnapshot;
class UWorld;
struct FPropertySelectionMap;

namespace UE::LevelSnapshots::Private
{
	/** Algorithm for diffing a snapshot */
	class FSnapshotSelectionBuilder
	{
	public:

		static FPropertySelectionMap DiffAndFilterSnapshot(UWorld* InWorld, ULevelSnapshot* InSnapshot, const ULevelSnapshotFilter* Filter);
		
	private:

		UWorld* World;
		ULevelSnapshot* Snapshot;
		const ULevelSnapshotFilter* Filter;

		FSnapshotSelectionBuilder(UWorld* InWorld, ULevelSnapshot* InSnapshot, const ULevelSnapshotFilter* Filter);

		FPropertySelectionMap DiffAndFilterSnapshot() const;
		
		void FilterModified(const TArray<AActor*>& ModifiedActors, FPropertySelectionMap& Result) const;
		void FilterRemoved(const TArray<FSoftObjectPath>& RemovedActors, FPropertySelectionMap& Result) const;
		void FilterAdded(const TArray<AActor*>& AddedActors, FPropertySelectionMap& Result) const;
	};
}

