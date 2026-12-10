// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if WITH_EDITOR

#include "UObject/WeakObjectPtr.h"
#include "Templates/SubclassOf.h"
#include "Misc/ArchiveMD5.h"
#include "WorldPartition/WorldPartitionActorContainerID.h"
#include "Memory/MemoryView.h"

class UWorld;
class FText;
class UWorldPartition;
class IWorldPartitionCell;
class FWorldPartitionCookPackageContext;
struct FWorldPartitionStreamingQuerySource;
class AActor;
class URuntimeHashExternalStreamingObjectBase;

struct FWorldPartitionUtils
{
	struct FSimulateCookSessionParams
	{
		TArray<TSubclassOf<AActor>> FilteredClasses;
	};

	class FSimulateCookedSession
	{
	public:

		ENGINE_API FSimulateCookedSession(UWorld* InWorld, const FSimulateCookSessionParams& Params = FSimulateCookSessionParams());
		ENGINE_API ~FSimulateCookedSession();

		/** Whether the cook simulation ran and gathered the packages to cook. */
		bool IsValid() const { return bSimulationSucceeded; }

		/** Returns whether a cook of the World Partition can be simulated, with the reason when it can't. */
		static ENGINE_API bool CanSimulateCook(const UWorldPartition* InWorldPartition, FText& OutReason);
		ENGINE_API bool ForEachStreamingCells(TFunctionRef<void(const IWorldPartitionCell*)> Func);
		ENGINE_API bool GetIntersectingCells(const TArray<FWorldPartitionStreamingQuerySource>& InSources, TArray<const IWorldPartitionCell*>& OutCells);

	private:
		ENGINE_API bool SimulateCook(const FSimulateCookSessionParams& Params);

		TArray<TObjectPtr<URuntimeHashExternalStreamingObjectBase>> InjectedStreamingObjects;
		FWorldPartitionCookPackageContext* CookContext;
		TWeakObjectPtr<UWorldPartition> WorldPartition;
		bool bSimulationSucceeded = false;
	};
};

namespace UE::Private::WorldPartition
{
	// Hash helpers
	template<class T, class HashBuilder> void UpdateHash(HashBuilder& Builder, const T& Value);

	template<class HashBuilder> void UpdateHash(HashBuilder& Builder, const FGuid& Value)
	{
		static_assert(sizeof(FGuid) == 4 * sizeof(uint32));
		Builder.Update(&Value, sizeof(FGuid));
	}

	template<class HashBuilder> void UpdateHash(HashBuilder& Builder, const FName& Value)
	{
		TCHAR NameBuffer[FName::StringBufferSize];
		uint32 Length = Value.ToStringTruncate(NameBuffer);
		Builder.Update(MakeMemoryView(NameBuffer, Length * sizeof(TCHAR)));
	}

	template<class HashBuilder> void UpdateHash(HashBuilder& Builder, const FString& Value)
	{
		Builder.Update(*Value, Value.Len() * sizeof(FString::ElementType));
	}


	template<class HashBuilder> void UpdateHash(HashBuilder& Builder, const FTopLevelAssetPath& Value)
	{
		UpdateHash(Builder, Value.GetPackageName());
		UpdateHash(Builder, Value.GetAssetName());
	}

	template<class HashBuilder> void UpdateHash(HashBuilder& Builder, const FTransform& Value)
	{
		Builder.Update(&Value, sizeof(FTransform));
	}

	template<class HashBuilder> void UpdateHash(HashBuilder& Builder, bool Value)
	{
		Builder.Update(&Value, sizeof(bool));
	}


	template<class HashBuilder> void UpdateHash(HashBuilder& Builder, const FActorContainerID& Value)
	{
		static_assert(sizeof(FActorContainerID) == sizeof(FGuid));
		Builder.Update(&Value, sizeof(FGuid));
	}

	template<class T, class HashBuilder> void UpdateHash(HashBuilder& Builder, const TArray<T>& Values)
	{
		for (const T& Val : Values)
		{
			UpdateHash(Builder, Val);
		}
	}
}

#endif
