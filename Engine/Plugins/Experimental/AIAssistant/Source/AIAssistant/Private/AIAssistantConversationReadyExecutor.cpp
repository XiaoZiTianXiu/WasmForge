// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AIAssistantConversationReadyExecutor.h"

#include "Async/Mutex.h"
#include "Async/UniqueLock.h"
#include "Templates/Function.h"
#include "Templates/UnrealTemplate.h"

namespace UE::AIAssistant
{
	FConversationReadyExecutor::FConversationReadyExecutor(
		FGetExecuteWhenReadyStateFunc&& GetExecuteWhenReadyStateFunc) :
			GetExecuteWhenReadyStateDelegate(MoveTemp(GetExecuteWhenReadyStateFunc))
	{
		Reset();
	}

	void FConversationReadyExecutor::Reset()
	{
		{
			UE::TUniqueLock Lock(StateMutex);
			bConfiguredAgentEnvironment = false;
			bCreatingConversation = false;
		}
		ResetExecuteWhenReady();
	}

	void FConversationReadyExecutor::NotifyAgentEnvironmentConfigured()
	{
		{
			UE::TUniqueLock Lock(StateMutex);
			bConfiguredAgentEnvironment = true;
		}
		UpdateExecuteWhenReady();
	}

	void FConversationReadyExecutor::NotifyAgentEnvironmentReconfiguring()
	{
		{
			UE::TUniqueLock Lock(StateMutex);
			bConfiguredAgentEnvironment = false;
		}
	}

	bool FConversationReadyExecutor::SetCreatingConversation(bool bNewCreatingConversation)
	{
		bool bPreviousCreatingConversation;
		bool bCreatingNewConversation;
		bool bCreatedNewConversation;
		{
			UE::TUniqueLock Lock(StateMutex);
			bPreviousCreatingConversation = bCreatingConversation;
			bCreatingConversation = bNewCreatingConversation;
			bCreatingNewConversation = !bPreviousCreatingConversation && bCreatingConversation;
			bCreatedNewConversation = bPreviousCreatingConversation && !bCreatingConversation;
		}
		if (bCreatingNewConversation)
		{
			ResetExecuteWhenReady();
		}
		if (bCreatedNewConversation)
		{
			UpdateExecuteWhenReady();
		}
		return bPreviousCreatingConversation;
	}

	FExecuteWhenReady::EExecuteWhenReadyState FConversationReadyExecutor::GetExecuteWhenReadyState()
	{
		if (GetExecuteWhenReadyStateDelegate)
		{
			auto ExecuteWhenReadyState = GetExecuteWhenReadyStateDelegate();
			if (ExecuteWhenReadyState != EExecuteWhenReadyState::Execute)
			{
				return ExecuteWhenReadyState;
			}
		}
		UE::TUniqueLock Lock(StateMutex);
		return !bConfiguredAgentEnvironment || bCreatingConversation
			? EExecuteWhenReadyState::Wait
			: EExecuteWhenReadyState::Execute;
	}

	void FConversationReadyExecutor::ClearExecutionQueueIfCreatingConversation()
	{
		bool bShouldReset;
		{
			UE::TUniqueLock Lock(StateMutex);
			bShouldReset = bCreatingConversation;
		}
		// ResetExecuteWhenReady invokes each cancellation callback; release StateMutex
		// before that so callbacks may safely re-enter the executor.
		if (bShouldReset)
		{
			ResetExecuteWhenReady();
		}
	}
}