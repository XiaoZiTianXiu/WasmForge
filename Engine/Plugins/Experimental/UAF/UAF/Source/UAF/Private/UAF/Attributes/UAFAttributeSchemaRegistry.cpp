// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/Attributes/UAFAttributeSchemaRegistry.h"

#include "Async/TransactionallySafeMutex.h"
#include "Async/UniqueLock.h"
#include "HAL/IConsoleManager.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "UAF/AbstractSkeleton/AbstractSkeletonSetBinding.h"
#include "UObject/UObjectGlobals.h"

namespace UE::UAF
{
	namespace Private
	{
		static FDelegateHandle GPostGarbageCollectHandle;

		// A set of all set bindings that currently own a baked schema. Added via worker threads.
		// Set bindings remove themselves in their BeginDestroy.
		static TSet<const UAbstractSkeletonSetBinding*> GSchemaOwners;
		static UE::FTransactionallySafeMutex GSchemaOwnersMutex;

		// Returns a snapshot so bindings can unregister themselves while we walk them
		static TArray<const UAbstractSkeletonSetBinding*> GetSchemaOwners()
		{
			UE::TUniqueLock Lock(GSchemaOwnersMutex);

			return GSchemaOwners.Array();
		}
	}

	static FAutoConsoleCommand GResetSchemasCommand(
		TEXT("UAF.ResetAttributeSchemas"),
		TEXT("A debug command to discard every stored UAF attribute schema"),
		FConsoleCommandDelegate::CreateLambda([]()
			{
				ResetAllAttributeSchemas();
			})
	);

	void RegisterSchemaOwner(TNonNullPtr<const UAbstractSkeletonSetBinding> SetBinding)
	{
		UE::TUniqueLock Lock(Private::GSchemaOwnersMutex);

		Private::GSchemaOwners.Add(SetBinding);
	}

	void UnregisterSchemaOwner(TNonNullPtr<const UAbstractSkeletonSetBinding> SetBinding)
	{
		UE::TUniqueLock Lock(Private::GSchemaOwnersMutex);

		Private::GSchemaOwners.Remove(SetBinding);
	}

	void PruneAllAttributeSchemas()
	{
		check(IsInGameThread());

		TRACE_CPUPROFILER_EVENT_SCOPE(UAF::PruneAllAttributeSchemas);

		for (const UAbstractSkeletonSetBinding* SetBinding : Private::GetSchemaOwners())
		{
			SetBinding->PruneAttributeSchemas();
		}
	}

	void ResetAllAttributeSchemas()
	{
		check(IsInGameThread());

		TRACE_CPUPROFILER_EVENT_SCOPE(UAF::ResetAllAttributeSchemas);

		for (const UAbstractSkeletonSetBinding* SetBinding : Private::GetSchemaOwners())
		{
			SetBinding->ResetAttributeSchemas();
		}
	}

	void RegisterAttributeSchemaPrune()
	{
		check(IsInGameThread());

		if (Private::GPostGarbageCollectHandle.IsValid())
		{
			return;
		}

		Private::GPostGarbageCollectHandle = FCoreUObjectDelegates::GetPostGarbageCollect().AddStatic(&PruneAllAttributeSchemas);
	}

	void UnregisterAttributeSchemaPrune()
	{
		check(IsInGameThread());

		if (!Private::GPostGarbageCollectHandle.IsValid())
		{
			return;
		}

		FCoreUObjectDelegates::GetPostGarbageCollect().Remove(Private::GPostGarbageCollectHandle);
		Private::GPostGarbageCollectHandle.Reset();
	}
}
