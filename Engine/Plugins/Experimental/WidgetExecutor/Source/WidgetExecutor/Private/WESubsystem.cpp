// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "WESubsystem.h"
#include "Async/WEPostSlateTickRunner.h"
#include "Async/WESelectOption.h"
#include "Engine/Engine.h"
#include "Engine/EngineTypes.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "Input/WEHeldInput.h"
#include "Misc/AssertionMacros.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/WeakObjectPtrTemplates.h"
#include "WELog.h"

namespace UE::WidgetExecutor::Private
{
	/**
	 * A delegate that completes Result once. It keeps the result alive across the wait: the subsystem holds the
	 * delegate, and so the strong ref, until it resolves. A refusal completes normally, with Result Refused and the
	 * reason, like the synchronous tools.
	 */
	template <typename TDelegate, typename TResponse, typename TResult>
	static TDelegate MakeCompletion(TResult* Result)
	{
		return TDelegate::CreateLambda([StrongResult = TStrongObjectPtr<TResult>(Result)](const TResponse& Response) mutable
		{
			checkf(StrongResult.IsValid(), TEXT("Expected the async result to be alive"));
			StrongResult->Complete(Response);
			StrongResult.Reset();
		});
	}
}

UWidgetExecutorSubsystem* UWidgetExecutorSubsystem::Get()
{
	return GEngine ? GEngine->GetEngineSubsystem<UWidgetExecutorSubsystem>() : nullptr;
}

bool UWidgetExecutorSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	// Nothing to act on without Slate, as on a dedicated server.
	return FSlateApplication::IsInitialized() && Super::ShouldCreateSubsystem(Outer);
}

void UWidgetExecutorSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	using namespace UE::WidgetExecutor::Private;

	Super::Initialize(Collection);
	SelectOptionRunner = MakeShared<FSelectOptionRunner>();
	PostSlateTickRunner = MakeShared<FPostSlateTickRunner>();
	HeldInput = MakeShared<FHeldInput>();
	WorldCleanupHandle = FWorldDelegates::OnWorldCleanup.AddUObject(this, &UWidgetExecutorSubsystem::OnWorldCleanup);
}

void UWidgetExecutorSubsystem::Deinitialize()
{
	FWorldDelegates::OnWorldCleanup.Remove(WorldCleanupHandle);
	WorldCleanupHandle.Reset();

	/**
	 * While Slate is still up. Pending actions are dropped unresolved, since their callers are shutting down too.
	 * Held input is released, so no button, finger or key outlives the tools that could release it.
	 */
	SelectOptionRunner.Reset();
	PostSlateTickRunner.Reset();
	HeldInput.Reset();

	Super::Deinitialize();
}

void UWidgetExecutorSubsystem::OnWorldCleanup(UWorld* World, bool /*bSessionEnded*/, bool /*bCleanupResources*/)
{
	// PIE and standalone game worlds only: a preview world closing, eg: a widget preview, takes no game UI with it.
	if (World == nullptr || (World->WorldType != EWorldType::Game && World->WorldType != EWorldType::PIE))
	{
		return;
	}

	const FWidgetExecutorReleaseHeldInputResponse Response = ReleaseHeldInput();
	if (Response.ReleasedCount > 0)
	{
		UE_LOGF(LogWidgetExecutor, Log, "Released %d held input(s) as game world %ls was torn down.", Response.ReleasedCount, *World->GetName());
	}
}

UObject* UWidgetExecutorSubsystem::ResolveToolDispatchTarget() const
{
	// Called on the CDO, so look the live instance up rather than returning this.
	return Get();
}

void UWidgetExecutorSubsystem::CancelStep(int32 StepId)
{
	if (PostSlateTickRunner.IsValid())
	{
		PostSlateTickRunner->Cancel(StepId);
	}
}

void UWidgetExecutorSubsystem::CancelClick(int32 ClickId)
{
	CancelStep(ClickId);
}

void UWidgetExecutorSubsystem::CancelDrag(int32 DragId)
{
	CancelStep(DragId);
}

void UWidgetExecutorSubsystem::CancelType(int32 TypeId)
{
	CancelStep(TypeId);
}

void UWidgetExecutorSubsystem::CancelPressKey(int32 PressKeyId)
{
	CancelStep(PressKeyId);
}

void UWidgetExecutorSubsystem::CancelAnalogInput(int32 AnalogInputId)
{
	CancelStep(AnalogInputId);
}

int32 UWidgetExecutorSubsystem::StartSelectOption(const FWidgetExecutorSelectOptionRequest& Request, FOnSelectOptionResolved OnResolved)
{
	if (!SelectOptionRunner.IsValid())
	{
		FWidgetExecutorSelectOptionResponse Response;
		Response.ErrorMessage = FText::AsCultureInvariant(TEXT("the Widget Executor subsystem is not running"));
		OnResolved.ExecuteIfBound(Response);
		return INDEX_NONE;
	}
	return SelectOptionRunner->Start(Request, MoveTemp(OnResolved));
}

void UWidgetExecutorSubsystem::CancelSelectOption(int32 SelectOptionId)
{
	if (SelectOptionRunner.IsValid())
	{
		SelectOptionRunner->Cancel(SelectOptionId);
	}
}

UWidgetExecutorPointerAsyncResult* UWidgetExecutorSubsystem::Click(const FWidgetExecutorClickRequest& Request)
{
	using namespace UE::WidgetExecutor::Private;

	UWidgetExecutorPointerAsyncResult* Result = NewObject<UWidgetExecutorPointerAsyncResult>();
	const int32 ClickId = StartClick(Request, MakeCompletion<FOnPointerResolved, FWidgetExecutorPointerResponse>(Result));
	if (ClickId != INDEX_NONE)
	{
		Result->WatchForCancellation(TEXT("Click"), [WeakThis = TWeakObjectPtr<UWidgetExecutorSubsystem>(this), ClickId]()
		{
			if (WeakThis.IsValid())
			{
				WeakThis->CancelClick(ClickId);
			}
		});
	}
	return Result;
}

UWidgetExecutorPointerAsyncResult* UWidgetExecutorSubsystem::Drag(const FWidgetExecutorDragRequest& Request)
{
	using namespace UE::WidgetExecutor::Private;

	UWidgetExecutorPointerAsyncResult* Result = NewObject<UWidgetExecutorPointerAsyncResult>();
	const int32 DragId = StartDrag(Request, MakeCompletion<FOnPointerResolved, FWidgetExecutorPointerResponse>(Result));
	if (DragId != INDEX_NONE)
	{
		Result->WatchForCancellation(TEXT("Drag"), [WeakThis = TWeakObjectPtr<UWidgetExecutorSubsystem>(this), DragId]()
		{
			if (WeakThis.IsValid())
			{
				WeakThis->CancelDrag(DragId);
			}
		});
	}
	return Result;
}

UWidgetExecutorInputAsyncResult* UWidgetExecutorSubsystem::Type(const FWidgetExecutorTypeRequest& Request)
{
	using namespace UE::WidgetExecutor::Private;

	UWidgetExecutorInputAsyncResult* Result = NewObject<UWidgetExecutorInputAsyncResult>();
	const int32 TypeId = StartType(Request, MakeCompletion<FOnInputResolved, FWidgetExecutorInputResponse>(Result));
	if (TypeId != INDEX_NONE)
	{
		Result->WatchForCancellation(TEXT("Type"), [WeakThis = TWeakObjectPtr<UWidgetExecutorSubsystem>(this), TypeId]()
		{
			if (WeakThis.IsValid())
			{
				WeakThis->CancelType(TypeId);
			}
		});
	}
	return Result;
}

UWidgetExecutorInputAsyncResult* UWidgetExecutorSubsystem::PressKey(const FWidgetExecutorPressKeyRequest& Request)
{
	using namespace UE::WidgetExecutor::Private;

	UWidgetExecutorInputAsyncResult* Result = NewObject<UWidgetExecutorInputAsyncResult>();
	const int32 PressKeyId = StartPressKey(Request, MakeCompletion<FOnInputResolved, FWidgetExecutorInputResponse>(Result));
	if (PressKeyId != INDEX_NONE)
	{
		Result->WatchForCancellation(TEXT("PressKey"), [WeakThis = TWeakObjectPtr<UWidgetExecutorSubsystem>(this), PressKeyId]()
		{
			if (WeakThis.IsValid())
			{
				WeakThis->CancelPressKey(PressKeyId);
			}
		});
	}
	return Result;
}

UWidgetExecutorInputAsyncResult* UWidgetExecutorSubsystem::AnalogInput(const FWidgetExecutorAnalogInputRequest& Request)
{
	using namespace UE::WidgetExecutor::Private;

	UWidgetExecutorInputAsyncResult* Result = NewObject<UWidgetExecutorInputAsyncResult>();
	const int32 AnalogInputId = StartAnalogInput(Request, MakeCompletion<FOnInputResolved, FWidgetExecutorInputResponse>(Result));
	if (AnalogInputId != INDEX_NONE)
	{
		Result->WatchForCancellation(TEXT("AnalogInput"), [WeakThis = TWeakObjectPtr<UWidgetExecutorSubsystem>(this), AnalogInputId]()
		{
			if (WeakThis.IsValid())
			{
				WeakThis->CancelAnalogInput(AnalogInputId);
			}
		});
	}
	return Result;
}

UWidgetExecutorSelectOptionAsyncResult* UWidgetExecutorSubsystem::SelectOption(const FWidgetExecutorSelectOptionRequest& Request)
{
	using namespace UE::WidgetExecutor::Private;

	UWidgetExecutorSelectOptionAsyncResult* Result = NewObject<UWidgetExecutorSelectOptionAsyncResult>();
	const int32 SelectOptionId = StartSelectOption(Request, MakeCompletion<FOnSelectOptionResolved, FWidgetExecutorSelectOptionResponse>(Result));
	if (SelectOptionId != INDEX_NONE)
	{
		Result->WatchForCancellation(TEXT("SelectOption"), [WeakThis = TWeakObjectPtr<UWidgetExecutorSubsystem>(this), SelectOptionId]()
		{
			if (WeakThis.IsValid())
			{
				WeakThis->CancelSelectOption(SelectOptionId);
			}
		});
	}
	return Result;
}
