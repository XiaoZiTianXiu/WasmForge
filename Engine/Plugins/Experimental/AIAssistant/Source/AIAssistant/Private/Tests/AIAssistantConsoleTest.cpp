// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Containers/UnrealString.h"
#include "HAL/IConsoleManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/Optional.h"
#include "Templates/Function.h"
#include "Templates/SharedPointer.h"
#include "Templates/UniquePtr.h"
#include "Templates/UnrealTemplate.h"

#include "AIAssistantConsole.h"
#include "Tests/AIAssistantProjectIdConsoleVar.h"
#include "Tests/AIAssistantTestFlags.h"
#include "Tests/AIAssistantUefnModeConsoleVar.h"

#if WITH_DEV_AUTOMATION_TESTS

using namespace UE::AIAssistant;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAIAssistantConsoleTestUefnModeVariableExists,
	"AIAssistant.Assistant.Console.UefnModeVariableExists",
	AIAssistantTest::Flags);

bool FAIAssistantConsoleTestUefnModeVariableExists::RunTest(const FString& UnusedParameters)
{
	return TestTrue(
		*FString::Printf(TEXT("%s Exists"), *UefnModeConsoleVariableName),
		FindUefnModeConsoleVariable() != nullptr);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAIAssistantConsoleTestUefnModeSubscriptionNotifyOnConstruction,
	"AIAssistant.Assistant.Console.UefnModeSubscriptionNotifyOnConstruction",
	AIAssistantTest::Flags);

bool FAIAssistantConsoleTestUefnModeSubscriptionNotifyOnConstruction::RunTest(
	const FString& UnusedParameters)
{
	if (!FindUefnModeConsoleVariable()) return false;

	ScopedUefnModeConsoleVariableRestorer Restorer;
	bool bCalledOnConstruction = false;
	FUefnModeSubscription Subscription(
		[&bCalledOnConstruction](bool) -> void
		{
			bCalledOnConstruction = true;
		});

	return TestTrue(TEXT("NotifiedOnConstruction"), bCalledOnConstruction);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAIAssistantConsoleTestUefnModeSubscriptionNotifyOnChange,
	"AIAssistant.Assistant.Console.UefnModeSubscriptionNotifyOnChange",
	AIAssistantTest::Flags);

bool FAIAssistantConsoleTestUefnModeSubscriptionNotifyOnChange::RunTest(
	const FString& UnusedParameters)
{
	auto* UefnModeConsoleVariable = FindUefnModeConsoleVariable();
	if (!UefnModeConsoleVariable) return false;

	auto Restorer = MakeShared<ScopedUefnModeConsoleVariableRestorer>();
	auto NumberOfNotifications = MakeShared<int>(0);
	auto bLastValue = MakeShared<TOptional<bool>>();
	auto Subscription = MakeShared<FUefnModeSubscription>(
		[NumberOfNotifications, bLastValue](bool bValue) -> void
		{
			(*NumberOfNotifications)++;
			bLastValue->Emplace(bValue);
		});

	bool bNewValue = !IsUefnMode();
	UefnModeConsoleVariable->Set(bNewValue);

	// Console variables update notifications are batched and sent asynchronously so check for the
	// change from a latent command.
	AddCommand(
		new FDelayedFunctionLatentCommand(
			[this, NumberOfNotifications, bLastValue, UefnModeConsoleVariable, bNewValue,
			 Subscription, Restorer]
			{
				// 1 for construction + 1 for an initial change.
				int ExpectedNumberOfNotifications = 2;
				(void)TestEqual(
					TEXT("ExpectedNotifications"),
					*NumberOfNotifications, ExpectedNumberOfNotifications);

				if (bLastValue->IsSet())
				{
					(void)TestEqual(
						TEXT("NotifiedWithValue"), bNewValue, bLastValue->GetValue());
				}
			},
			ConsoleVariableUpdateDelayInSeconds));
	
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAIAssistantConsoleTestUefnModeSubscriptionNotNotifiedWithNoChange,
	"AIAssistant.Assistant.Console.UefnModeSubscriptionNotNotifiedWithNoChange",
	AIAssistantTest::Flags);

bool FAIAssistantConsoleTestUefnModeSubscriptionNotNotifiedWithNoChange::RunTest(
	const FString& UnusedParameters)
{
	auto* UefnModeConsoleVariable = FindUefnModeConsoleVariable();
	if (!UefnModeConsoleVariable) return false;

	auto Restorer = MakeShared<ScopedUefnModeConsoleVariableRestorer>();
	auto NumberOfNotifications = MakeShared<int>(0);
	auto Subscription = MakeShared<FUefnModeSubscription>(
		[NumberOfNotifications](bool) -> void
		{
			(*NumberOfNotifications)++;
		});

	bool bNewValue = IsUefnMode();
	UefnModeConsoleVariable->Set(bNewValue);

	// Console variables update notifications are batched and sent asynchronously so check for the
	// change from a latent command.
	AddCommand(
		new FDelayedFunctionLatentCommand(
			[this, NumberOfNotifications, UefnModeConsoleVariable, Subscription, Restorer]
			{
				int ExpectedNumberOfNotifications = 1;  // 1 for construction
				(void)TestEqual(
					TEXT("ExpectedNotifications"),
					*NumberOfNotifications, ExpectedNumberOfNotifications);
			},
			ConsoleVariableUpdateDelayInSeconds));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FAIAssistantConsoleTestUefnModeSubscriptionNotNotifiedWhenUnsubscribed,
	"AIAssistant.Assistant.Console.UefnModeSubscriptionNotNotifiedWhenUnsubscribed",
	AIAssistantTest::Flags);

bool FAIAssistantConsoleTestUefnModeSubscriptionNotNotifiedWhenUnsubscribed::RunTest(
	const FString& UnusedParameters)
{
	auto* UefnModeConsoleVariable = FindUefnModeConsoleVariable();
	if (!UefnModeConsoleVariable) return false;

	auto Restorer = MakeShared<ScopedUefnModeConsoleVariableRestorer>();
	auto NumberOfNotifications = MakeShared<int>(0);
	{
		FUefnModeSubscription Subscription(
			[NumberOfNotifications](bool) -> void
			{
				(*NumberOfNotifications)++;
			});
	}

	bool bNewValue = !IsUefnMode();
	UefnModeConsoleVariable->Set(bNewValue);

	// Console variables update notifications are batched and sent asynchronously so check for the
	// change from a latent command.
	AddCommand(
		new FDelayedFunctionLatentCommand(
			[this, NumberOfNotifications, UefnModeConsoleVariable, Restorer]
			{
				int ExpectedNumberOfNotifications = 1;  // 1 for construction
				(void)TestEqual(
					TEXT("ExpectedNotifications"),
					*NumberOfNotifications, ExpectedNumberOfNotifications);
			},
			ConsoleVariableUpdateDelayInSeconds));
	return true;
}

BEGIN_DEFINE_SPEC(
	FAIAssistantConsoleProjectId,
	"AIAssistant.Assistant.Console.ProjectId",
	AIAssistantTest::Flags)
	IConsoleVariable* ProjectIdConsoleVariable = nullptr;
	TUniquePtr<ScopedProjectIdConsoleVariableRestorer> Restorer;

	// Runs Work after the engine tick that delivers batched console variable change
	// notifications. Work settles the latent test itself, so it can chain another wait.
	void RunAfterConsoleVariableUpdate(TFunction<void()>&& Work);
END_DEFINE_SPEC(FAIAssistantConsoleProjectId)

namespace
{
	// A distinct value per test. Notification is edge triggered on the console variable's
	// value, and the restore an earlier test queued may not have been delivered yet, so a
	// value shared between tests would make them order dependent.
	const TCHAR* ChangedProjectId = TEXT("2b0a5f1c-3d4e-4a6b-8c9d-0e1f2a3b4c5d");
	const TCHAR* RepeatedProjectId = TEXT("7f6e5d4c-3b2a-4190-8877-665544332211");
	const TCHAR* UnsubscribedProjectId = TEXT("9a8b7c6d-5e4f-4302-9110-aabbccddeeff");
}

void FAIAssistantConsoleProjectId::RunAfterConsoleVariableUpdate(TFunction<void()>&& Work)
{
	AddCommand(new FDelayedFunctionLatentCommand(
		MoveTemp(Work), ConsoleVariableUpdateDelayInSeconds));
}

void FAIAssistantConsoleProjectId::Define()
{
	BeforeEach([this]
		{
			ProjectIdConsoleVariable = FindProjectIdConsoleVariable();
			Restorer = MakeUnique<ScopedProjectIdConsoleVariableRestorer>();
		});

	AfterEach([this]
		{
			Restorer.Reset();
		});

	It(TEXT("registers a console variable for the host's project id"), [this]
		{
			TestNotNull(TEXT("ProjectIdConsoleVariable"), ProjectIdConsoleVariable);
		});

	LatentIt(TEXT("notifies a subscriber when the project id changes"),
		[this](const FDoneDelegate& Done)
		{
			if (!TestNotNull(TEXT("ProjectIdConsoleVariable"), ProjectIdConsoleVariable) ||
				!ProjectIdConsoleVariable)
			{
				Done.Execute();
				return;
			}

			const TSharedRef<int32> NotificationCount = MakeShared<int32>(0);
			const TSharedRef<FProjectIdSubscription> Subscription =
				MakeShared<FProjectIdSubscription>(
					[NotificationCount]() -> void { ++(*NotificationCount); });

			ProjectIdConsoleVariable->Set(ChangedProjectId);

			RunAfterConsoleVariableUpdate(
				[this, Done, NotificationCount, Subscription]
				{
					TestEqual(TEXT("NotificationCount"), *NotificationCount, 1);
					Done.Execute();
				});
		});

	// Writing the same value again is not a change, so the guard must suppress the second
	// notification.
	LatentIt(TEXT("does not notify a subscriber again when the project id is rewritten unchanged"),
		[this](const FDoneDelegate& Done)
		{
			if (!TestNotNull(TEXT("ProjectIdConsoleVariable"), ProjectIdConsoleVariable) ||
				!ProjectIdConsoleVariable)
			{
				Done.Execute();
				return;
			}

			const TSharedRef<int32> NotificationCount = MakeShared<int32>(0);
			const TSharedRef<FProjectIdSubscription> Subscription =
				MakeShared<FProjectIdSubscription>(
					[NotificationCount]() -> void { ++(*NotificationCount); });

			ProjectIdConsoleVariable->Set(RepeatedProjectId);

			// The first write has to reach the sink before the second one is made. Both in
			// one frame would collapse into a single change and never exercise the guard.
			RunAfterConsoleVariableUpdate(
				[this, Done, NotificationCount, Subscription]
				{
					if (!TestEqual(
						TEXT("NotificationCountAfterChange"), *NotificationCount, 1))
					{
						Done.Execute();
						return;
					}

					ProjectIdConsoleVariable->Set(RepeatedProjectId);

					RunAfterConsoleVariableUpdate(
						[this, Done, NotificationCount, Subscription]
						{
							TestEqual(
								TEXT("NotificationCountAfterRewrite"), *NotificationCount, 1);
							Done.Execute();
						});
				});
		});

	LatentIt(TEXT("does not notify a subscriber that has been destroyed"),
		[this](const FDoneDelegate& Done)
		{
			if (!TestNotNull(TEXT("ProjectIdConsoleVariable"), ProjectIdConsoleVariable) ||
				!ProjectIdConsoleVariable)
			{
				Done.Execute();
				return;
			}

			const TSharedRef<int32> NotificationCount = MakeShared<int32>(0);
			{
				FProjectIdSubscription Subscription(
					[NotificationCount]() -> void { ++(*NotificationCount); });
			}

			ProjectIdConsoleVariable->Set(UnsubscribedProjectId);

			RunAfterConsoleVariableUpdate(
				[this, Done, NotificationCount]
				{
					TestEqual(TEXT("NotificationCount"), *NotificationCount, 0);
					Done.Execute();
				});
		});
}

#endif