// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Containers/UnrealString.h"
#include "Misc/AutomationTest.h"

#include "AIAssistantConversationReadyExecutor.h"
#include "AIAssistantExecuteWhenReady.h"
#include "AIAssistantTestFlags.h"

using namespace UE::AIAssistant;

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAIAssistantConversationReadyExecutorSetCreatingConversationTest,
	"AIAssistant.Assistant.ConversationReadyExecutor.SetCreatingConversation",
	AIAssistantTest::Flags);

bool FAIAssistantConversationReadyExecutorSetCreatingConversationTest::RunTest(
	const FString& UnusedParameters)
{
	FConversationReadyExecutor ConversationReadyExecutor;
	(void)TestFalse(
		TEXT("No change to conversation state"),
		ConversationReadyExecutor.SetCreatingConversation(false));
	(void)TestFalse(
		TEXT("Creating conversation"),
		ConversationReadyExecutor.SetCreatingConversation(true));
	(void)TestTrue(
		TEXT("Still creating conversation"),
		ConversationReadyExecutor.SetCreatingConversation(true));
	(void)TestTrue(
		TEXT("Created conversation"),
		ConversationReadyExecutor.SetCreatingConversation(false));
	(void)TestFalse(
		TEXT("No change to conversation state after creation"),
		ConversationReadyExecutor.SetCreatingConversation(false));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAIAssistantConversationReadyExecutorExecuteOnConstructionTest,
	"AIAssistant.Assistant.ConversationReadyExecutor.ExecuteOnConstruction",
	AIAssistantTest::Flags);

bool FAIAssistantConversationReadyExecutorExecuteOnConstructionTest::RunTest(
	const FString& UnusedParameters)
{
	FConversationReadyExecutor ConversationReadyExecutor;
	(void)TestFalse(
		TEXT("NotConfigured"),
		ConversationReadyExecutor.IsAgentEnvironmentConfigured());

	bool bExecuted = false;
	ConversationReadyExecutor.ExecuteWhenReady(
		[&bExecuted](EExecuteWhenReadyResult Result) -> void
		{
			if (Result == EExecuteWhenReadyResult::Execute) bExecuted = true;
		});
	(void)TestFalse(TEXT("Not configured on construction"), bExecuted);

	ConversationReadyExecutor.NotifyAgentEnvironmentConfigured();
	(void)TestTrue(TEXT("Ready when configured"), bExecuted);
	(void)TestTrue(TEXT("Configured"), ConversationReadyExecutor.IsAgentEnvironmentConfigured());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAIAssistantConversationReadyExecutorExecuteAfterResetTest,
	"AIAssistant.Assistant.ConversationReadyExecutor.ExecuteAfterReset",
	AIAssistantTest::Flags);

bool FAIAssistantConversationReadyExecutorExecuteAfterResetTest::RunTest(
	const FString& UnusedParameters)
{
	FConversationReadyExecutor ConversationReadyExecutor;
	ConversationReadyExecutor.NotifyAgentEnvironmentConfigured();
	// Block execution.
	(void)ConversationReadyExecutor.SetCreatingConversation(true);

	int ExecutedCount = 0;
	bool bCancelledOnReset = false;
	ConversationReadyExecutor.ExecuteWhenReady(
		[&ExecutedCount, &bCancelledOnReset](EExecuteWhenReadyResult Result) -> void
		{
			if (Result == EExecuteWhenReadyResult::Cancel) bCancelledOnReset = true;
			else ++ExecutedCount;
		});
	// Reset should drain the queue and fire each callable's cancellation channel
	// so captured promises can resolve with an error.
	ConversationReadyExecutor.Reset();
	(void)TestEqual(TEXT("NothingExecuted"), ExecutedCount, 0);
	(void)TestTrue(TEXT("CancellationFiredOnReset"), bCancelledOnReset);

	// Creating a new conversation flushes enqueued executions.
	(void)TestFalse(TEXT("WasReset"), ConversationReadyExecutor.SetCreatingConversation(true));
	ConversationReadyExecutor.ExecuteWhenReady(
		[&ExecutedCount](EExecuteWhenReadyResult Result) -> void
		{
			if (Result == EExecuteWhenReadyResult::Execute) ++ExecutedCount;
		});
	// Notification should execute the enqueued operation.
	(void)ConversationReadyExecutor.SetCreatingConversation(false);
	ConversationReadyExecutor.NotifyAgentEnvironmentConfigured();
	(void)TestEqual(TEXT("ExecutedOnce"), ExecutedCount, 1);

	// Should execute anything else now we've notified that the conversation is ready.
	ConversationReadyExecutor.ExecuteWhenReady(
		[&ExecutedCount](EExecuteWhenReadyResult Result) -> void
		{
			if (Result == EExecuteWhenReadyResult::Execute) ++ExecutedCount;
		});
	(void)TestEqual(TEXT("ExecutedTwice"), ExecutedCount, 2);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAIAssistantConversationReadyExecutorExecuteAfterConversationCreatedTest,
	"AIAssistant.Assistant.ConversationReadyExecutor.ExecuteAfterConversationCreated",
	AIAssistantTest::Flags);

bool FAIAssistantConversationReadyExecutorExecuteAfterConversationCreatedTest::RunTest(
	const FString& UnusedParameters)
{
	FConversationReadyExecutor ConversationReadyExecutor;
	ConversationReadyExecutor.NotifyAgentEnvironmentConfigured();
	(void)ConversationReadyExecutor.SetCreatingConversation(true);
	bool bExecuted = false;
	ConversationReadyExecutor.ExecuteWhenReady(
		[&bExecuted](EExecuteWhenReadyResult Result) -> void
		{
			if (Result == EExecuteWhenReadyResult::Execute) bExecuted = true;
		});
	(void)TestFalse(TEXT("Not executed while creating conversation"), bExecuted);

	(void)ConversationReadyExecutor.SetCreatingConversation(false);
	(void)TestTrue(TEXT("Executed after conversation created"), bExecuted);
	return true;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAIAssistantConversationReadyExecutorOnlyExecuteLastAfterConversationCreatedTest,
	"AIAssistant.Assistant.ConversationReadyExecutor.OnlyExecuteLastAfterConversationCreated",
	AIAssistantTest::Flags);

bool FAIAssistantConversationReadyExecutorOnlyExecuteLastAfterConversationCreatedTest::RunTest(
	const FString& UnusedParameters)
{
	FConversationReadyExecutor ConversationReadyExecutor;
	ConversationReadyExecutor.NotifyAgentEnvironmentConfigured();
	(void)ConversationReadyExecutor.SetCreatingConversation(true);
	int ExecutedItem = 0;
	ConversationReadyExecutor.ExecuteWhenReady(
		[&ExecutedItem](EExecuteWhenReadyResult Result) -> void
		{
			if (Result == EExecuteWhenReadyResult::Execute) ExecutedItem = 1;
		});
	ConversationReadyExecutor.ExecuteWhenReady(
		[&ExecutedItem](EExecuteWhenReadyResult Result) -> void
		{
			if (Result == EExecuteWhenReadyResult::Execute) ExecutedItem = 2;
		});
	ConversationReadyExecutor.ExecuteWhenReady(
		[&ExecutedItem](EExecuteWhenReadyResult Result) -> void
		{
			if (Result == EExecuteWhenReadyResult::Execute) ExecutedItem = 3;
		});
	(void)TestEqual(TEXT("Not executed while creating conversation"), ExecutedItem, 0);

	(void)ConversationReadyExecutor.SetCreatingConversation(false);
	(void)TestEqual(TEXT("Executed after conversation created"), ExecutedItem, 3);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAIAssistantConversationReadyExecutorDelegateReadyStateTest,
	"AIAssistant.Assistant.ConversationReadyExecutor.DelegateReadyState",
	AIAssistantTest::Flags);

bool FAIAssistantConversationReadyExecutorDelegateReadyStateTest::RunTest(
	const FString& UnusedParameters)
{
	FExecuteWhenReady::EExecuteWhenReadyState ExecuteWhenReadyState =
		FExecuteWhenReady::EExecuteWhenReadyState::Wait;
	FConversationReadyExecutor ConversationReadyExecutor(
		[&ExecuteWhenReadyState]() -> FExecuteWhenReady::EExecuteWhenReadyState
		{
			return ExecuteWhenReadyState;
		});
	ConversationReadyExecutor.NotifyAgentEnvironmentConfigured();

	const FString LastExecutionNothing = TEXT("Nothing");
	FString LastExecution = LastExecutionNothing;
	bool bFirstCancelled = false;
	ConversationReadyExecutor.ExecuteWhenReady(
		[&LastExecution, &bFirstCancelled](EExecuteWhenReadyResult Result) -> void
		{
			if (Result == EExecuteWhenReadyResult::Cancel) bFirstCancelled = true;
			else LastExecution = TEXT("First");
		});
	(void)TestEqual(TEXT("Should wait on the delegate"), LastExecution, LastExecutionNothing);

	ExecuteWhenReadyState = FExecuteWhenReady::EExecuteWhenReadyState::Reject;
	ConversationReadyExecutor.UpdateExecuteWhenReady();
	(void)TestEqual(
		TEXT("Pending execution should be cleared from the queue."),
		LastExecution, LastExecutionNothing);
	(void)TestTrue(
		TEXT("Reject should fire the cancellation channel."), bFirstCancelled);

	ExecuteWhenReadyState = FExecuteWhenReady::EExecuteWhenReadyState::Execute;
	const FString LastExecutionLast = TEXT("Nothing");
	ConversationReadyExecutor.ExecuteWhenReady(
		[&LastExecution, &LastExecutionLast](EExecuteWhenReadyResult Result) -> void
		{
			if (Result == EExecuteWhenReadyResult::Execute) LastExecution = LastExecutionLast;
		});
	(void)TestEqual(
		TEXT("Only the most recent function should be executed."),
		LastExecution, LastExecutionLast);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAIAssistantConversationReadyExecutorNotifyAgentEnvironmentReconfiguringTest,
	"AIAssistant.Assistant.ConversationReadyExecutor.NotifyAgentEnvironmentReconfiguring",
	AIAssistantTest::Flags);

bool FAIAssistantConversationReadyExecutorNotifyAgentEnvironmentReconfiguringTest::RunTest(
	const FString& UnusedParameters)
{
	FConversationReadyExecutor ConversationReadyExecutor;
	ConversationReadyExecutor.NotifyAgentEnvironmentConfigured();
	(void)TestTrue(TEXT("Configured"), ConversationReadyExecutor.IsAgentEnvironmentConfigured());

	// reconfiguring should clear the configured flag
	ConversationReadyExecutor.NotifyAgentEnvironmentReconfiguring();
	(void)TestFalse(TEXT("NotConfiguredAfterReconfiguring"), ConversationReadyExecutor.IsAgentEnvironmentConfigured());

	// executor should block when agent is not configured
	bool bExecuted = false;
	ConversationReadyExecutor.ExecuteWhenReady(
		[&bExecuted](EExecuteWhenReadyResult Result) -> void
		{
			if (Result == EExecuteWhenReadyResult::Execute) bExecuted = true;
		});
	(void)TestFalse(TEXT("NotExecutedWhileReconfiguring"), bExecuted);

	// executor should unblock when agent is configured
	ConversationReadyExecutor.NotifyAgentEnvironmentConfigured();
	(void)TestTrue(TEXT("ExecutedAfterReconfigured"), bExecuted);
	(void)TestTrue(TEXT("ConfiguredAgain"), ConversationReadyExecutor.IsAgentEnvironmentConfigured());
	return true;
}

#endif