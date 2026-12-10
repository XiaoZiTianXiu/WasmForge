// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Engine/EngineBaseTypes.h"
#include "Misc/Optional.h"

#define UE_API UAF_API

struct FAnimNextGraphLODPose;
struct FAnimNextGraphReferencePose;
struct FAnimNextModuleInstance;

namespace UE::UAF
{
	struct FModuleTaskContext;

	/**
	 * Replaces the pose a system writes, on its way to whatever consumes it.
	 *
	 * For a host that has to animate over a system's result without anything inside that system's graph
	 * knowing about it. A system with no filter installed is unaffected.
	 *
	 * Called on the thread the module runs on, from inside the write, once for each write a system
	 * makes in a frame. A filter that only wants one of them decides that for itself.
	 *
	 * The filtered pose replaces the system's output, so an event in a later phase that reads the output
	 * builds on the filtered result.
	 *
	 * A filter may add or remove filters, itself included, from inside FilterSystemOutput. A filter removed
	 * during a write does not run for the rest of it, and one added runs from the next write.
	 */
	class ISystemOutputFilter
	{
	public:
		virtual ~ISystemOutputFilter() = default;

		// Replaces the pose the system has just written. The reference pose and LOD describe its format.
		// InTickGroup is the phase the writing event belongs to, so a filter that only wants one of them
		// can leave the others alone. Unset when the write did not come from a module event tick function.
		virtual void FilterSystemOutput(
			const FModuleTaskContext& InContext,
			FAnimNextGraphLODPose& InOutPose,
			const FAnimNextGraphReferencePose& InRefPose,
			int32 InLOD,
			TOptional<ETickingGroup> InTickGroup) = 0;
	};

	// Identifies one installed filter, so whoever added it can remove exactly that one
	struct FSystemOutputFilterHandle
	{
		uint32 Id = 0;

		bool IsValid() const
		{
			return Id != 0;
		}

		void Reset()
		{
			Id = 0;
		}
	};
}

namespace UE::UAF
{
	// Installs a filter on the system this module is running. Filters run in ascending priority, and those of
	// equal priority in the order they were added. The filter has to outlive its installation.
	// Called from the module's own thread. Returns an invalid handle when the module has no output to filter.
	UE_API FSystemOutputFilterHandle AddSystemOutputFilter(FAnimNextModuleInstance& InModuleInstance, ISystemOutputFilter* InFilter, int32 InPriority = 0);

	// Removes a filter added by AddSystemOutputFilter. Does nothing for an invalid or already removed handle.
	UE_API void RemoveSystemOutputFilter(FAnimNextModuleInstance& InModuleInstance, FSystemOutputFilterHandle InHandle);
}

#undef UE_API
