// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/Map.h"
#include "Containers/Ticker.h"
#include "Containers/UnrealString.h"
#include "CoreTypes.h"
#include "Input/WEPointer.h"
#include "Templates/SharedPointer.h"
#include "Templates/UniquePtr.h"
#include "WESubsystem.h"
#include "WETypes.h"

class SWidget;
class SWindow;

namespace UE::WidgetExecutor::Private
{
	using FOnSelectOptionResolved = UWidgetExecutorSubsystem::FOnSelectOptionResolved;

	/**
	 * Runs SelectOption requests across frames: clicks the widget, then each frame looks for the option among the
	 * text that appeared since, and clicks it. Each click presses on one frame and releases on the next, as the
	 * Click tool does. Waiting on the core ticker instead of ticking Slate inside the call keeps the tool from
	 * re-entering Slate, and lets popups that build their items over several frames finish.
	 *
	 * The option is searched in windows opened since the click, which is where the editor puts a popup, and in the
	 * clicked widget's own window, which is where a game viewport puts it (PIE, -game, cooked builds).
	 */
	class FSelectOptionRunner
	{
	public:
		~FSelectOptionRunner();

		/** Starts a request. See UWidgetExecutorSubsystem::StartSelectOption. */
		int32 Start(const FWidgetExecutorSelectOptionRequest& Request, FOnSelectOptionResolved OnResolved);

		void Cancel(int32 SelectOptionId);

		/** How many requests have not resolved. */
		int32 NumPending() const
		{
			return PendingRequests.Num() + (ResolvingId != INDEX_NONE ? 1 : 0);
		}

	private:
		struct FPending
		{
			int32 Id = INDEX_NONE;
			FWidgetExecutorSelectOptionRequest Request;
			FOnSelectOptionResolved OnResolved;

			/** The opening click while its button is down. The frame after the press releases it. */
			TUniquePtr<FHeldClick> OpeningPress;

			/** What the opening click did, reported when no option gets clicked. */
			FWidgetExecutorPointerResponse OpeningClick;

			/** The click on the option while its button is down, with the text it matched. */
			TUniquePtr<FHeldClick> OptionPress;
			FString OptionText;

			TArray<TWeakPtr<SWindow>> WindowsBefore;

			/** The clicked widget's window, searched for a popup hosted inside it. */
			TWeakPtr<SWindow> OwnerWindow;

			/**
			 * Text visible in OwnerWindow before the click, by text block, which a popup hosted there must not be
			 * confused with. A block whose text changed since counts as new, as a list reusing its rows does.
			 */
			TMap<TWeakPtr<SWidget>, FString> TextsBefore;

			double DeadlineSeconds = 0.0;

			/** Frames the request has waited for its option, reported as the response's ElapsedFrames. */
			int32 ElapsedFrames = 0;
		};

		/** Takes the request one frame further, and fills OutResponse once the option is clicked or given up on. False while still going. */
		static bool TryResolve(FPending& Pending, FWidgetExecutorSelectOptionResponse& OutResponse);

		bool Tick(float DeltaTime);

		TArray<FPending> PendingRequests;
		int32 NextId = 0;

		/** The request Tick took out of PendingRequests to resolve, and whether a handler cancelled it meanwhile. */
		int32 ResolvingId = INDEX_NONE;
		bool bResolvingCancelled = false;
		FTSTicker::FDelegateHandle TickerHandle;
	};
}
