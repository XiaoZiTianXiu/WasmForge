// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AsyncFunctionResult/AsyncFunctionResultUtils.h"
#include "AsyncFunctionResult/AsyncFunctionResultString.h"
#include "AsyncFunctionResult/AsyncFunctionResultVoid.h"
#include "Containers/Ticker.h"
#include "Misc/AutomationTest.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/WeakObjectPtrTemplates.h"

#if WITH_DEV_AUTOMATION_TESTS

BEGIN_DEFINE_SPEC(
	FAsyncFunctionResultUtilsSpec,
	"System.AsyncFunctionResult.Utils",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
END_DEFINE_SPEC(FAsyncFunctionResultUtilsSpec)

void FAsyncFunctionResultUtilsSpec::Define()
{
	Describe(TEXT("MakeErrorResult"), [this]()
		{
			It(TEXT("returns a result that has already failed with the error."), [this]()
				{
					UAsyncFunctionResultString* Result =
						UE::AsyncFunctionResult::MakeErrorResult<UAsyncFunctionResultString>(TEXT("Tool: bad argument."));
					TestTrue(TEXT("IsComplete"), Result->bIsComplete);
					TestEqual(TEXT("Error"), Result->Error, FString(TEXT("Tool: bad argument.")));
				});
		});

	Describe(TEXT("MakeFailureError"), [this]()
		{
			It(TEXT("returns the reason of a failure."), [this]()
				{
					const FText Reason = FText::AsCultureInvariant(TEXT("Disk full."));
					TestEqual(TEXT("Error"), UE::AsyncFunctionResult::MakeFailureError(false, Reason), FString(TEXT("Disk full.")));
				});

			It(TEXT("returns GenericError for a failure without a reason."), [this]()
				{
					TestEqual(TEXT("Error"),
						UE::AsyncFunctionResult::MakeFailureError(false, FText::GetEmpty()),
						UE::AsyncFunctionResult::GenericError);
				});

			It(TEXT("returns CancelError for a cancellation, whatever the reason."), [this]()
				{
					const FText Reason = FText::AsCultureInvariant(TEXT("Disk full."));
					TestEqual(TEXT("Error"), UE::AsyncFunctionResult::MakeFailureError(true, Reason), UE::AsyncFunctionResult::CancelError);
				});

			It(TEXT("returns the reason of a failure that cannot be canceled."), [this]()
				{
					const FText Reason = FText::AsCultureInvariant(TEXT("Disk full."));
					TestEqual(TEXT("Error"), UE::AsyncFunctionResult::MakeFailureError(Reason), FString(TEXT("Disk full.")));
				});

			It(TEXT("returns GenericError for a failure that cannot be canceled and has an empty string reason."), [this]()
				{
					const FString Reason;
					TestEqual(TEXT("Error"), UE::AsyncFunctionResult::MakeFailureError(Reason), UE::AsyncFunctionResult::GenericError);
				});

			It(TEXT("returns the string reason of a failure that cannot be canceled."), [this]()
				{
					const FString Reason(TEXT("Disk full."));
					TestEqual(TEXT("Error"), UE::AsyncFunctionResult::MakeFailureError(Reason), Reason);
				});

			It(TEXT("returns the reason of a failure given as a string."), [this]()
				{
					const FString Reason(TEXT("Disk full."));
					TestEqual(TEXT("Error"), UE::AsyncFunctionResult::MakeFailureError(false, Reason), Reason);
				});

			It(TEXT("returns GenericError for a failure with an empty string reason."), [this]()
				{
					const FString Reason;
					TestEqual(TEXT("Error"), UE::AsyncFunctionResult::MakeFailureError(false, Reason), UE::AsyncFunctionResult::GenericError);
				});

			It(TEXT("returns CancelError for a cancellation with a string reason."), [this]()
				{
					const FString Reason(TEXT("Disk full."));
					TestEqual(TEXT("Error"), UE::AsyncFunctionResult::MakeFailureError(true, Reason), UE::AsyncFunctionResult::CancelError);
				});
		});

	Describe(TEXT("RunOnNextTick"), [this]()
		{
			It(TEXT("runs the function on the next core tick, not before, and lets it complete the result."), [this]()
				{
					bool bRan = false;
					UAsyncFunctionResultString* Result = UE::AsyncFunctionResult::RunOnNextTick<UAsyncFunctionResultString>(
						[&bRan](const TStrongObjectPtr<UAsyncFunctionResultString>& PendingResult)
						{
							bRan = true;
							PendingResult->SetValue(TEXT("Done"));
						});
					TStrongObjectPtr<UAsyncFunctionResultString> StrongResult(Result);
					TestFalse(TEXT("NotRunYet"), bRan);
					TestFalse(TEXT("PendingAfterCall"), Result->bIsComplete);

					FTSTicker::GetCoreTicker().Tick(0.0f);

					TestTrue(TEXT("Ran"), bRan);
					TestTrue(TEXT("IsComplete"), Result->bIsComplete);
					TestEqual(TEXT("Value"), Result->Value, FString(TEXT("Done")));
				});

			It(TEXT("keeps the result alive while the function holds it."), [this]()
				{
					TStrongObjectPtr<UAsyncFunctionResultVoid> Held;
					const TWeakObjectPtr<UAsyncFunctionResultVoid> Started = UE::AsyncFunctionResult::RunOnNextTick<UAsyncFunctionResultVoid>(
						[&Held](const TStrongObjectPtr<UAsyncFunctionResultVoid>& PendingResult)
						{
							Held = PendingResult;
						});
					FTSTicker::GetCoreTicker().Tick(0.0f);
					CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);

					if (TestTrue(TEXT("StillValid"), Started.IsValid() && Held.Get() == Started.Get()))
					{
						TestTrue(TEXT("Completes later"), Held->SetCompleted());
					}
				});
		});
}

#endif  // WITH_DEV_AUTOMATION_TESTS
