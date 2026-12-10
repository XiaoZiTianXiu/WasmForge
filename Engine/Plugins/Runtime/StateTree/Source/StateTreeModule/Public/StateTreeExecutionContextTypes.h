// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "StateTreeExecutionTypes.h"
#include "StateTreeStatePath.h"
#include "Misc/NotNull.h"

#define UE_API STATETREEMODULE_API

class UStateTree;

namespace UE::StateTree::ExecutionContext
{
	/** Helper that combines the state handle and its tree asset. */
	struct FStateHandleContext
	{
		FStateHandleContext() = default;
		FStateHandleContext(TNotNull<const UStateTree*> InStateTree, FStateTreeStateHandle InStateHandle)
			: StateTree(InStateTree)
			, StateHandle(InStateHandle)
		{
		}
		
		bool operator==(const FStateHandleContext&) const = default;
		
		const UStateTree* StateTree = nullptr;
		FStateTreeStateHandle StateHandle;
	};

	/** Interface of structure that can store temporary frames and states. */
	struct ITemporaryStorage
	{
		virtual ~ITemporaryStorage() = default;

		struct FFrameAndParent
		{
			FStateTreeExecutionFrame* Frame = nullptr;
			UE::StateTree::FActiveFrameID ParentFrameID;
		};

		virtual FFrameAndParent GetExecutionFrame(UE::StateTree::FActiveFrameID ID) = 0;
		virtual UE::StateTree::FActiveState GetStateHandle(UE::StateTree::FActiveStateID ID) const = 0;
		virtual TConstArrayView<FStateTreeExecutionFrame> GetTemporaryFrames() const = 0;
	};

	UE_API const FStateTreeExecutionFrame* FindExecutionFrame(FActiveFrameID InFrameID, TConstArrayView<FStateTreeExecutionFrame> InActiveFrames, TConstArrayView<FStateTreeExecutionFrame> InTemporaryFrames);

	/** Completion status of a single task, as returned by GetCompletionStatus. */
	struct FTaskCompletionInfo
	{
		/** Node index of the task in the StateTree asset. */
		int32 TaskNodeIndex = INDEX_NONE;
		/** Name of the task. */
		FName Name;
		/** Completion status of this task. */
		ETaskCompletionStatus Status = ETaskCompletionStatus::Running;
		/** True if the task is enabled and participates in execution. Mirrors FStateTreeTaskBase::bTaskEnabled on the compiled asset node. */
		bool bTaskEnabled = true;
		/**
		 * True if this task's result is considered when computing the owning state's aggregated completion status.
		 * Derived from the baked CompletionMask — NOT from FStateTreeTaskBase::bConsideredForCompletion, which is editor-only.
		 * Can be false while bTaskEnabled is true (e.g. background tasks that run without driving state completion).
		 */
		bool bConsideredForCompletion = true;
	};

	/** Completion status of one active state and all its tasks, as returned by GetCompletionStatus. */
	struct FStateCompletionInfo
	{
		/** The StateTree asset containing the state. */
		TObjectPtr<const UStateTree> StateTree = nullptr;
		/** Handle to the state. Invalid when representing global tasks. */
		FStateTreeStateHandle StateHandle;
		/** Aggregated completion status for this state (derived from its tasks and control type). */
		ETaskCompletionStatus CompletionStatus = ETaskCompletionStatus::Running;
		/** Completion status of each task in this state. */
		TArray<FTaskCompletionInfo> Tasks;
	};
} // UE::StateTree::ExecutionContext

#undef UE_API
