// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Async/WESelectOption.h"
#include "Containers/ContainerAllocationPolicies.h"
#include "Framework/Application/SlateApplication.h"
#include "GenericPlatform/GenericApplication.h"
#include "HAL/PlatformTime.h"
#include "Internationalization/Text.h"
#include "Input/WEInputScope.h"
#include "Input/WEPointer.h"
#include "InputCoreTypes.h"
#include "Layout/Children.h"
#include "Math/Vector2D.h"
#include "Query/WEReachability.h"
#include "Templates/Function.h"
#include "Templates/Tuple.h"
#include "Templates/UniquePtr.h"
#include "Templates/ValueOrError.h"
#include "UObject/NameTypes.h"
#include "WECommon.h"
#include "WELog.h"
#include "Widgets/SWidget.h"
#include "Widgets/SWindow.h"
#include "Widgets/Text/STextBlock.h"

namespace UE::WidgetExecutor::Private
{
	constexpr const TCHAR* SelectOptionTool = TEXT("SelectOption");

	/** How many texts the failure message lists, so an agent can see what the popup offers. */
	constexpr int32 MaxListedTexts = 12;

	/** How many matching texts one search keeps, to try the next when the first cannot be clicked. */
	constexpr int32 MaxMatches = 8;

	/**
	 * The children to walk under Widget. A caching SInvalidationPanel or a retaining SRetainerWidget reports none,
	 * which would hide every option under it, so those fall back to the reflector's list. Other empty lists are empty
	 * on purpose, eg: SListPanel while its rows wait for a refresh, whose rows are unsafe to read.
	 */
	static FChildren* GetChildrenToWalk(SWidget& Widget)
	{
		FChildren* Children = Widget.GetChildren();
		return Children->Num() == 0 && Widget.Advanced_IsInvalidationRoot() ? Widget.Debug_GetChildrenForReflector() : Children;
	}

	/** Visits the visible text blocks under Root, breadth first, until Visit returns true. */
	static void VisitVisibleTexts(const TSharedRef<SWidget>& Root, TFunctionRef<bool(const TSharedRef<STextBlock>&)> Visit)
	{
		static const FLazyName TextBlockType("STextBlock");

		TArray<TSharedRef<SWidget>, TInlineAllocator<256>> Queue;
		Queue.Add(Root);
		for (int32 QueueIndex = 0; QueueIndex < Queue.Num(); ++QueueIndex)
		{
			const TSharedRef<SWidget> Current = Queue[QueueIndex];
			if (!Current->GetVisibility().IsVisible())
			{
				continue;
			}

			if (Current->GetType() == TextBlockType && Visit(StaticCastSharedRef<STextBlock>(Current)))
			{
				return;
			}

			FChildren* Children = GetChildrenToWalk(*Current);
			for (int32 ChildIndex = 0; ChildIndex < Children->Num(); ++ChildIndex)
			{
				Queue.Add(Children->GetChildAt(ChildIndex));
			}
		}
	}

	struct FOptionMatch
	{
		TSharedRef<SWidget> Widget;
		FString Text;
	};

	/** What a search for the option found: the matching texts in tree order, and the other new texts to report when none. */
	struct FOptionSearch
	{
		TArray<FOptionMatch, TInlineAllocator<MaxMatches>> Matches;
		TArray<FString, TInlineAllocator<MaxListedTexts>> OtherTexts;
	};

	/**
	 * Looks under Root for visible text blocks matching the request. TextsBefore, when given, lists the text that was
	 * there before the click, to skip.
	 */
	static void FindOption(const TSharedRef<SWidget>& Root, const FWidgetExecutorSelectOptionRequest& Request,
		const TMap<TWeakPtr<SWidget>, FString>* TextsBefore, FOptionSearch& InOutSearch)
	{
		VisitVisibleTexts(Root, [&Request, TextsBefore, &InOutSearch](const TSharedRef<STextBlock>& TextBlock)
		{
			FString Text = TextBlock->GetText().ToString();
			if (TextsBefore != nullptr)
			{
				const FString* TextBefore = TextsBefore->Find(TWeakPtr<SWidget>(TextBlock));
				if (TextBefore != nullptr && *TextBefore == Text)
				{
					return false;
				}
			}

			const bool bMatches = Request.bMatchSubstring
				? Text.Contains(Request.Option, ESearchCase::IgnoreCase)
				: Text.Equals(Request.Option, ESearchCase::CaseSensitive);
			if (bMatches)
			{
				InOutSearch.Matches.Add(FOptionMatch{ TextBlock, MoveTemp(Text) });
				return InOutSearch.Matches.Num() == MaxMatches;
			}

			if (!Text.IsEmpty() && InOutSearch.OtherTexts.Num() < MaxListedTexts)
			{
				InOutSearch.OtherTexts.AddUnique(MoveTemp(Text));
			}
			return false;
		});
	}

	static FWidgetExecutorSelectOptionResponse RefuseSelect(FName Ref, const FString& Reason)
	{
		return Refuse<FWidgetExecutorSelectOptionResponse>(SelectOptionTool, Ref, Reason);
	}

	/**
	 * The response once the opening click was sent but no option was clicked. Not Refused, which promises that
	 * nothing was sent: whatever the click opened is still open.
	 */
	static FWidgetExecutorSelectOptionResponse MakeNotSelected(const FWidgetExecutorPointerResponse& OpeningClick, FName Ref, const FString& Reason)
	{
		UE_LOGF(LogWidgetExecutor, Log, "SelectOption on '%ls' picked no option: %ls", *Ref.ToString(), *Reason);

		FWidgetExecutorSelectOptionResponse Response;
		static_cast<FWidgetExecutorPointerResponse&>(Response) = OpeningClick;
		Response.Result = EWidgetExecutorInputResult::Unhandled;
		Response.ErrorMessage = FText::AsCultureInvariant(
			Reason + TEXT(" The widget was clicked, so whatever it opened is still open: press Escape to close it."));
		return Response;
	}

	FSelectOptionRunner::~FSelectOptionRunner()
	{
		if (TickerHandle.IsValid())
		{
			FTSTicker::RemoveTicker(TickerHandle);
		}
	}

	int32 FSelectOptionRunner::Start(const FWidgetExecutorSelectOptionRequest& Request, FOnSelectOptionResolved OnResolved)
	{
		auto RefuseNow = [&Request, &OnResolved](const FString& Reason)
		{
			OnResolved.ExecuteIfBound(RefuseSelect(Request.Ref, Reason));
			return INDEX_NONE;
		};

		FString Reason;
		const TSharedPtr<SWidget> Widget = IsSlateRunning(Reason) ? ResolveRef(Request.Ref, Reason) : nullptr;
		if (!Widget.IsValid())
		{
			return RefuseNow(Reason);
		}
		if (Request.Option.IsEmpty())
		{
			return RefuseNow(TEXT("Option is required and must not be empty: pass the text of the option to pick"));
		}
		if (const TOptional<FString> TimeoutReason = CheckSecondsInRange(TEXT("TimeoutSeconds"), Request.TimeoutSeconds))
		{
			return RefuseNow(TimeoutReason.GetValue());
		}

		FPending Pending;
		Pending.Request = Request;
		Pending.OnResolved = MoveTemp(OnResolved);

		FSlateApplication& SlateApp = FSlateApplication::Get();
		TArray<TSharedRef<SWindow>> WindowsBefore;
		SlateApp.GetAllVisibleWindowsOrdered(WindowsBefore);
		Pending.WindowsBefore.Append(WindowsBefore);

		if (const TSharedPtr<SWindow> OwnerWindow = SlateApp.FindWidgetWindow(Widget.ToSharedRef()))
		{
			Pending.OwnerWindow = OwnerWindow;
			VisitVisibleTexts(OwnerWindow.ToSharedRef(), [&Pending](const TSharedRef<STextBlock>& TextBlock)
			{
				Pending.TextsBefore.Add(TextBlock, TextBlock->GetText().ToString());
				return false;
			});
		}

		TValueOrError<TUniquePtr<FHeldClick>, FString> OpeningPress = FHeldClick::Press(Widget.ToSharedRef());
		if (OpeningPress.HasError())
		{
			Pending.OnResolved.ExecuteIfBound(RefuseSelect(Request.Ref, OpeningPress.GetError()));
			return INDEX_NONE;
		}

		Pending.OpeningPress = OpeningPress.StealValue();
		Pending.Id = NextId++;
		PendingRequests.Add(MoveTemp(Pending));
		if (!TickerHandle.IsValid())
		{
			TickerHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateRaw(this, &FSelectOptionRunner::Tick));
		}
		return PendingRequests.Last().Id;
	}

	void FSelectOptionRunner::Cancel(int32 SelectOptionId)
	{
		if (SelectOptionId == ResolvingId)
		{
			bResolvingCancelled = true;
		}
		PendingRequests.RemoveAll([SelectOptionId](const FPending& Pending) { return Pending.Id == SelectOptionId; });
	}

	bool FSelectOptionRunner::TryResolve(FPending& Pending, FWidgetExecutorSelectOptionResponse& OutResponse)
	{
		const FName Ref = Pending.Request.Ref;
		if (!FSlateApplication::IsInitialized())
		{
			OutResponse = MakeNotSelected(Pending.OpeningClick, Ref, TEXT("Slate shut down before the option appeared."));
			return true;
		}

		if (Pending.OpeningPress.IsValid())
		{
			Pending.OpeningClick = Pending.OpeningPress->Release();
			Pending.OpeningPress.Reset();

			// Counted from here: the wait is for the option, not for what the handlers of the click took.
			Pending.DeadlineSeconds = FPlatformTime::Seconds() + Pending.Request.TimeoutSeconds;
			return false;
		}

		if (Pending.OptionPress.IsValid())
		{
			static_cast<FWidgetExecutorPointerResponse&>(OutResponse) = Pending.OptionPress->Release();
			Pending.OptionPress.Reset();
			OutResponse.SelectedOption = MoveTemp(Pending.OptionText);
			return true;
		}

		FOptionSearch Search;
		bool bOpenedMenuWindow = false;
		TArray<TSharedRef<SWindow>> VisibleWindows;
		FSlateApplication::Get().GetAllVisibleWindowsOrdered(VisibleWindows);
		for (const TSharedRef<SWindow>& Window : VisibleWindows)
		{
			const bool bExistedBefore = Pending.WindowsBefore.ContainsByPredicate(
				[&Window](const TWeakPtr<SWindow>& Before) { return Before.Pin() == Window; });
			if (!bExistedBefore)
			{
				bOpenedMenuWindow |= Window->GetType() == EWindowType::Menu;
				FindOption(Window, Pending.Request, nullptr, Search);
			}
			if (!Search.Matches.IsEmpty())
			{
				break;
			}
		}

		/**
		 * A game viewport hosts its popups in the window they were opened from, so nothing new shows up above. Once
		 * a menu window did open, the options are in it: text that turns up in the owner window meanwhile (eg: a list
		 * refreshing its rows) is unrelated, and clicking it would be a wrong action reported as a success.
		 */
		const TSharedPtr<SWindow> OwnerWindow = Pending.OwnerWindow.Pin();
		if (Search.Matches.IsEmpty() && !bOpenedMenuWindow && OwnerWindow.IsValid())
		{
			FindOption(OwnerWindow.ToSharedRef(), Pending.Request, &Pending.TextsBefore, Search);
		}

		/**
		 * An option that was just created has no geometry until its popup paints, so an unreachable one is waited for.
		 * The first match that can be clicked is, which lets a disabled or clipped one be passed over.
		 */
		FString UnreachableReason;
		for (FOptionMatch& Match : Search.Matches)
		{
			// Checked before the cursor moves, so an option without geometry yet does not drag it around while waiting.
			FString Reason;
			const FVector2D OptionCenter = WidgetScreenPointAt(*Match.Widget, FWidgetExecutorNormalizedPoint());
			if (HasArrangedSize(*Match.Widget, Reason))
			{
				MovePlatformCursorForPointerInput(OptionCenter);
			}
			if (!Reason.IsEmpty() || !PointReachesWidget(Match.Widget, OptionCenter, Reason))
			{
				if (UnreachableReason.IsEmpty())
				{
					UnreachableReason = MoveTemp(Reason);
				}
				continue;
			}

			TValueOrError<TUniquePtr<FHeldClick>, FString> OptionPress = FHeldClick::Press(Match.Widget);
			if (OptionPress.HasError())
			{
				LogRefusal(SelectOptionTool, Ref, OptionPress.GetError());
				OutResponse = MakeNotSelected(Pending.OpeningClick, Ref, FString::Printf(
					TEXT("Option '%s' appeared but could not be clicked: %s."), *Match.Text, *OptionPress.GetError()));
				return true;
			}

			// The next frame releases it, which is what picks the option.
			Pending.OptionPress = OptionPress.StealValue();
			Pending.OptionText = MoveTemp(Match.Text);
			return false;
		}

		if (FPlatformTime::Seconds() < Pending.DeadlineSeconds)
		{
			return false;
		}

		if (!Search.Matches.IsEmpty())
		{
			OutResponse = MakeNotSelected(Pending.OpeningClick, Ref, FString::Printf(
				TEXT("Option '%s' appeared but could not be clicked within %g s: %s."), *Search.Matches[0].Text, Pending.Request.TimeoutSeconds,
					*UnreachableReason));
			return true;
		}

		FString Reason = FString::Printf(TEXT("No option %s '%s' appeared within %g s of clicking the widget."),
			Pending.Request.bMatchSubstring ? TEXT("containing") : TEXT("with text"), *Pending.Request.Option, Pending.Request.TimeoutSeconds);
		if (Search.OtherTexts.IsEmpty())
		{
			Reason += TEXT(" No new text appeared either, so the widget may not open a list.");
		}
		else
		{
			Reason += FString::Printf(TEXT(" Text that appeared instead: '%s'."), *FString::Join(Search.OtherTexts, TEXT("', '")));
		}
		OutResponse = MakeNotSelected(Pending.OpeningClick, Ref, Reason);
		return true;
	}

	bool FSelectOptionRunner::Tick(float /*DeltaTime*/)
	{
		// Delegates run after the loop: one may start another SelectOption, which appends to PendingRequests.
		TArray<TPair<FOnSelectOptionResolved, FWidgetExecutorSelectOptionResponse>, TInlineAllocator<2>> Resolved;
		TArray<int32, TInlineAllocator<4>> IdsToResolve;
		for (const FPending& Pending : PendingRequests)
		{
			IdsToResolve.Add(Pending.Id);
		}

		for (const int32 Id : IdsToResolve)
		{
			const int32 Index = PendingRequests.IndexOfByPredicate([Id](const FPending& Pending) { return Pending.Id == Id; });
			if (Index == INDEX_NONE)
			{
				continue;
			}

			/**
			 * Taken out of the list while it resolves: clicking the option runs its handlers, which may cancel this
			 * request or start another, and either would move the entry under a reference into the list.
			 */
			FPending Current = MoveTemp(PendingRequests[Index]);
			PendingRequests.RemoveAt(Index);
			ResolvingId = Id;
			bResolvingCancelled = false;

			++Current.ElapsedFrames;
			FWidgetExecutorSelectOptionResponse Response;
			const bool bResolved = TryResolve(Current, Response);
			Response.ElapsedFrames = Current.ElapsedFrames;
			ResolvingId = INDEX_NONE;

			// Cancelled from a handler of its own click: dropped without resolving, as any cancelled request is.
			if (bResolvingCancelled)
			{
				continue;
			}
			if (bResolved)
			{
				Resolved.Emplace(MoveTemp(Current.OnResolved), MoveTemp(Response));
			}
			else
			{
				PendingRequests.Add(MoveTemp(Current));
			}
		}

		for (TPair<FOnSelectOptionResolved, FWidgetExecutorSelectOptionResponse>& Entry : Resolved)
		{
			Entry.Key.ExecuteIfBound(Entry.Value);
		}

		if (PendingRequests.IsEmpty())
		{
			TickerHandle.Reset();
			return false;
		}
		return true;
	}
}
