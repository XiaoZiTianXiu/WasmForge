// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Async/Mutex.h"
#include "Templates/Function.h"
#include "Templates/UnrealTemplate.h"

#include "AIAssistantExecuteWhenReady.h"

namespace UE::AIAssistant
{
	// Handles enqueuing of operations against a conversation until it's ready to accept messages.
	class FConversationReadyExecutor : public FExecuteWhenReady
	{
	public:
		using FGetExecuteWhenReadyStateFunc = TFunction<FExecuteWhenReady::EExecuteWhenReadyState()>;

	public:
		// Construct with a delegate that retrieves additional execution when ready state.
		AIASSISTANT_API FConversationReadyExecutor(
			FGetExecuteWhenReadyStateFunc&& GetExecuteWhenReadyStateDelegate =
				FGetExecuteWhenReadyStateFunc());

		virtual ~FConversationReadyExecutor() = default;

		// Reset to the initial state.
		AIASSISTANT_API void Reset();

		// Notify the executor that the agent environment has been configured.
		AIASSISTANT_API void NotifyAgentEnvironmentConfigured();

		// Notify the executor that the agent environment is being reconfigured.
		AIASSISTANT_API void NotifyAgentEnvironmentReconfiguring();

		// Whether the agent environment has been configured.
		bool IsAgentEnvironmentConfigured() const { return bConfiguredAgentEnvironment; }

		// Set the creating conversation flag returning the previous value.
		AIASSISTANT_API bool SetCreatingConversation(bool bNewCreatingConversation);

		template<class CallableType>
		void ExecuteWhenReady(CallableType&& Callable)
		{
			ClearExecutionQueueIfCreatingConversation();
			FExecuteWhenReady::ExecuteWhenReady(Forward<CallableType>(Callable));
		}

	protected:
		AIASSISTANT_API FExecuteWhenReady::EExecuteWhenReadyState GetExecuteWhenReadyState() override;

	private:
		AIASSISTANT_API void ClearExecutionQueueIfCreatingConversation();

	private:
		mutable UE::FMutex StateMutex;
		bool bConfiguredAgentEnvironment;
		bool bCreatingConversation;
		FGetExecuteWhenReadyStateFunc GetExecuteWhenReadyStateDelegate;

	};
}
