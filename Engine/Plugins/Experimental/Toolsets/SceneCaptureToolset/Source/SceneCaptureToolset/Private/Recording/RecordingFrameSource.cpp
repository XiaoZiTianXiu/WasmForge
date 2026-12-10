// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Recording/RecordingFrameSource.h"

#include "Async/ParallelFor.h"
#include "Containers/ArrayView.h"
#include "CoreGlobals.h"
#include "Engine/Engine.h"
#include "Engine/EngineTypes.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "FrameGrabber.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformTime.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/App.h"
#include "PixelFormat.h"
#include "RenderingThread.h"
#include "SceneCaptureRecordingTypes.h"
#include "Slate/SceneViewport.h"
#include "UObject/WeakObjectPtrTemplates.h"
#include "Widgets/SViewport.h"
#include "Widgets/SWindow.h"

#if WITH_EDITOR
#include "EditorViewportClient.h"
#include "Internationalization/Text.h"
#include "Recording/EditorViewportRegistry.h"
#include "SEditorViewport.h"
#endif

#define LOCTEXT_NAMESPACE "SceneCaptureRecordingFrameSource"

namespace UE::SceneCaptureToolset::Recording
{
	namespace
	{
#if WITH_EDITOR
		/** Shown in the viewport's options menu while the override holds; also the key the override is removed by. */
		FText GetRealtimeOverrideName()
		{
			return LOCTEXT("RealtimeOverride", "Viewport recording");
		}
#endif

		struct FTimePayload : public IFramePayload
		{
			explicit FTimePayload(double InTimeSeconds)
				: TimeSeconds(InTimeSeconds)
			{
			}

			double TimeSeconds = 0.0;
		};

		/** r.SceneCaptureToolset.MaxResolution, which SceneCaptureToolset.cpp defines. */
		int32 GetMaxResolutionCVar()
		{
			static IConsoleVariable* const CVar = IConsoleManager::Get().FindConsoleVariable(TEXT("r.SceneCaptureToolset.MaxResolution"));
			return CVar ? FMath::Max(1, CVar->GetInt()) : 4096;
		}

		// The Microsoft H.264 encoder MFT's frame-size maximum, either orientation; a hardware encoder may accept more.
		constexpr int32 MaxEncoderLongEdge = 4096;
		constexpr int32 MaxEncoderShortEdge = 2304;

		/** Aspect changes up to this fraction are rounding, not a resize worth reporting. */
		constexpr double AspectTolerance = 0.01;

		/**
		 * How often FindWidgetWindow confirms the window the viewport's parent chain leads to, since a container can
		 * keep a widget parented without arranging it.
		 */
		constexpr double HostWindowRecheckSeconds = 0.25;

		/** Whether Slate draws InWindow, which it skips while the window is hidden or minimized. */
		bool CanWindowPresent(const SWindow& InWindow)
		{
			return InWindow.IsVisible() && !InWindow.IsWindowMinimized();
		}

		double GetAspect(FIntPoint Size)
		{
			return Size.Y > 0 ? static_cast<double>(Size.X) / Size.Y : 0.0;
		}

		/**
		 * Box-filters a top-down SourceSize frame to OutputSize: each output pixel averages the source pixels it
		 * covers, or repeats the nearest one when OutputSize is the larger.
		 */
		void ResampleFrame(TConstArrayView<FColor> Source, FIntPoint SourceSize, FIntPoint OutputSize, TArray<FColor>& OutPixels)
		{
			const auto GetSpanStart = [](int32 OutputIndex, int32 SourceLength, int32 OutputLength)
			{
				return static_cast<int32>(static_cast<int64>(OutputIndex) * SourceLength / OutputLength);
			};
			TArray<int32> ColumnStarts;
			ColumnStarts.SetNumUninitialized(OutputSize.X + 1);
			for (int32 X = 0; X <= OutputSize.X; ++X)
			{
				ColumnStarts[X] = GetSpanStart(X, SourceSize.X, OutputSize.X);
			}
			OutPixels.SetNumUninitialized(OutputSize.X * OutputSize.Y);
			ParallelFor(OutputSize.Y, [Source, SourceSize, OutputSize, &ColumnStarts, &OutPixels, &GetSpanStart](int32 Y)
			{
				const int32 RowStart = GetSpanStart(Y, SourceSize.Y, OutputSize.Y);
				const int32 RowEnd = FMath::Max(RowStart + 1, GetSpanStart(Y + 1, SourceSize.Y, OutputSize.Y));
				for (int32 X = 0; X < OutputSize.X; ++X)
				{
					const int32 ColumnStart = ColumnStarts[X];
					const int32 ColumnEnd = FMath::Max(ColumnStart + 1, ColumnStarts[X + 1]);
					uint32 SumR = 0;
					uint32 SumG = 0;
					uint32 SumB = 0;
					for (int32 SourceY = RowStart; SourceY < RowEnd; ++SourceY)
					{
						const FColor* Row = Source.GetData() + static_cast<int64>(SourceY) * SourceSize.X;
						for (int32 SourceX = ColumnStart; SourceX < ColumnEnd; ++SourceX)
						{
							SumR += Row[SourceX].R;
							SumG += Row[SourceX].G;
							SumB += Row[SourceX].B;
						}
					}
					const uint32 Count = static_cast<uint32>((RowEnd - RowStart) * (ColumnEnd - ColumnStart));
					OutPixels[Y * OutputSize.X + X] = FColor(static_cast<uint8>(SumR / Count), static_cast<uint8>(SumG / Count), static_cast<uint8>(SumB / Count), 255);
				}
			});
		}

		/**
		 * Records an FSceneViewport through FFrameGrabber, which crops the viewport's rectangle out of its window's
		 * finished backbuffer. The grabber finds that window and computes that rectangle once, so it is rebuilt
		 * whenever the viewport moves within its window, changes size or moves to another window, as an asset editor
		 * tab does when it is dragged out or docked back in. It grabs at the viewport's own size and box-filters here,
		 * since FFrameGrabber scales with point sampling whenever the backbuffer matches its window, which aliases.
		 */
		class FViewportFrameGrabberSource final : public IRecordingFrameSource
		{
		public:
			FViewportFrameGrabberSource(const TSharedRef<FSceneViewport>& InViewport, const TSharedRef<SViewport>& InViewportWidget,
				const TSharedRef<SWindow>& InHostWindow, FIntPoint InOutputSize, FString&& InViewportName, TArray<FString>&& InWarnings)
				: Viewport(InViewport)
				, ViewportWidget(InViewportWidget)
				, HostWindow(InHostWindow)
				, LastHostWindowCheckSeconds(FPlatformTime::Seconds())
				, ViewportName(MoveTemp(InViewportName))
				, OutputSize(InOutputSize)
				, InitialViewportSize(InViewport->GetSizeXY())
				, GrabberWindow(InHostWindow)
				, PendingWarnings(MoveTemp(InWarnings))
			{
			}

			virtual ~FViewportFrameGrabberSource() override
			{
				ShutdownGrabber();
#if WITH_EDITOR
				RemoveRealtimeOverride();
#endif
			}

			void SetWorld(UWorld* InWorld, UGameViewportClient* InGameViewportClient)
			{
				World = InWorld;
				GameViewportClient = InGameViewportClient;
			}

#if WITH_EDITOR
			/** Also makes the viewport realtime until capture stops: a non-realtime client redraws only when invalidated. */
			void SetEditorViewport(const TSharedRef<SEditorViewport>& InEditorViewport)
			{
				EditorViewport = InEditorViewport;
				bRecordsEditorViewport = true;
				if (const TSharedPtr<FEditorViewportClient> Client = InEditorViewport->GetViewportClient())
				{
					Client->AddRealtimeOverride(true, GetRealtimeOverrideName());
					RealtimeOverrideClient = Client;
				}
			}
#endif

			void StartCapture()
			{
				const TSharedPtr<FSceneViewport> PinnedViewport = Viewport.Pin();
				const TSharedPtr<SWindow> Host = ResolveHostWindow(true);
				if (PinnedViewport && Host)
				{
					BuildGrabber(PinnedViewport.ToSharedRef(), Host.ToSharedRef());
				}
			}

			virtual FIntPoint GetOutputSize() const override
			{
				return OutputSize;
			}

			virtual bool IsAlive() const override
			{
				if (!Viewport.IsValid() || !ViewportWidget.IsValid())
				{
					return false;
				}
#if WITH_EDITOR
				// Closing an asset editor destroys its viewport widget, while the window, if it was docked, lives on.
				if (bRecordsEditorViewport && !EditorViewport.IsValid())
				{
					return false;
				}
#endif
				// No window condition: a viewport in no window is hidden, like a minimized one, and RequestFrame leaves a gap.
				if (World.IsExplicitlyNull())
				{
					return true;
				}
				const UWorld* PinnedWorld = World.Get();
				return PinnedWorld && !PinnedWorld->bIsTearingDown;
			}

			virtual void RequestFrame(double TimeSeconds) override
			{
				if (bStopped)
				{
					return;
				}
				const TSharedPtr<FSceneViewport> PinnedViewport = Viewport.Pin();
				if (!PinnedViewport)
				{
					return;
				}
				TSharedPtr<SWindow> Host = ResolveHostWindow(false);
				if (Host && HasGeometryChanged(*PinnedViewport, *Host))
				{
					// Moving to another window leaves the cached one valid, and the position measured against it meaningless.
					Host = ResolveHostWindow(true);
				}
				if (!Host)
				{
					// Hidden, as in a background tab, mid-drag, or a hidden or minimized window: nothing presents it, and
					// the window it left may still present other content where it was. A grabber left running would also
					// queue a timestamp per request for the next presented frames to be paired with. Capture resumes on
					// the rebuild once a window presents it again.
					DrainGrabber(HeldFrames);
#if WITH_DEV_AUTOMATION_TESTS
					++Counters.HiddenSkips;
#endif
					if (!bWarnedHidden)
					{
						bWarnedHidden = true;
						PendingWarnings.Add(TEXT("The viewport was hidden for part of the recording, so the video has a gap."));
					}
					return;
				}
				const bool bGrabberParked = !Grabber && GrabberViewportSize.X > 0 && GrabberViewportSize.Y > 0;
				if (Host != GrabberWindow.Pin() || bGrabberParked || HasGeometryChanged(*PinnedViewport, *Host))
				{
					RebuildGrabber(PinnedViewport.ToSharedRef(), Host.ToSharedRef());
				}
				if (Grabber)
				{
					Grabber->CaptureThisFrame(MakeShared<FTimePayload, ESPMode::ThreadSafe>(TimeSeconds));
#if WITH_DEV_AUTOMATION_TESTS
					++Counters.CaptureRequests;
#endif
				}
			}

			virtual void CollectFrames(TArray<FRecordedFrame>& OutFrames) override
			{
				OutFrames.Append(MoveTemp(HeldFrames));
				HeldFrames.Reset();
				CollectGrabberFrames(OutFrames);
			}

			virtual void CollectWarnings(TArray<FString>& OutWarnings) override
			{
				OutWarnings.Append(MoveTemp(PendingWarnings));
				PendingWarnings.Reset();
			}

			virtual void Stop(TArray<FRecordedFrame>& OutFrames) override
			{
				if (bStopped)
				{
					return;
				}
				bStopped = true;
				OutFrames.Append(MoveTemp(HeldFrames));
				HeldFrames.Reset();
				DrainGrabber(OutFrames);
#if WITH_EDITOR
				RemoveRealtimeOverride();
#endif
			}

			virtual void AttachOverlay(const TSharedRef<SWidget>& Widget) override
			{
				if (UGameViewportClient* Client = GameViewportClient.Get())
				{
					// Above game UI, so the indicator cannot be covered by it.
					Client->AddViewportWidgetContent(Widget, 1000);
				}
#if WITH_EDITOR
				else if (const TSharedPtr<SEditorViewport> PinnedEditorViewport = EditorViewport.Pin())
				{
					PinnedEditorViewport->AddOverlayWidget(Widget);
				}
#endif
			}

			virtual void DetachOverlay(const TSharedRef<SWidget>& Widget) override
			{
				if (UGameViewportClient* Client = GameViewportClient.Get())
				{
					Client->RemoveViewportWidgetContent(Widget);
				}
#if WITH_EDITOR
				else if (const TSharedPtr<SEditorViewport> PinnedEditorViewport = EditorViewport.Pin())
				{
					PinnedEditorViewport->RemoveOverlayWidget(Widget);
				}
#endif
			}

			virtual TOptional<FVector2D> GetViewportTopRightOnScreen() const override
			{
				const TSharedPtr<SViewport> PinnedWidget = ViewportWidget.Pin();
				if (!PinnedWidget)
				{
					return {};
				}
				// Absolute space is desktop space for the widgets of a top-level window.
				return FVector2D(PinnedWidget->GetTickSpaceGeometry().GetAbsolutePositionAtCoordinates(FVector2D(1.0, 0.0)));
			}

			virtual FString GetViewportName() const override
			{
				return ViewportName;
			}

#if WITH_DEV_AUTOMATION_TESTS
			virtual FFrameSourceTestCounters GetCountersForTesting() const override
			{
				return Counters;
			}
#endif

		private:
			/**
			 * The window presenting the viewport widget now, or null while none does: the widget is in no window, a
			 * widget above it is hidden, or its window is hidden or minimized. Every call walks the widget's parent
			 * chain, so a detach is seen in the tick it happens. FindWidgetWindow confirms the chain's window only when
			 * that window changes, when bForce is set, or every HostWindowRecheckSeconds.
			 */
			TSharedPtr<SWindow> ResolveHostWindow(bool bForce)
			{
				const TSharedPtr<SWindow> ChainWindow = FindPresentingAncestorWindow();
				if (!ChainWindow)
				{
					HostWindow.Reset();
					return nullptr;
				}
				const double NowSeconds = FPlatformTime::Seconds();
				if (!bForce && ChainWindow == HostWindow.Pin() && NowSeconds - LastHostWindowCheckSeconds < HostWindowRecheckSeconds)
				{
					return ChainWindow;
				}
				LastHostWindowCheckSeconds = NowSeconds;
				const TSharedPtr<SViewport> PinnedWidget = ViewportWidget.Pin();
				const TSharedPtr<SWindow> FoundWindow = PinnedWidget && FSlateApplication::IsInitialized()
					? FSlateApplication::Get().FindWidgetWindow(PinnedWidget.ToSharedRef())
					: nullptr;
				const TSharedPtr<SWindow> Confirmed = FoundWindow == ChainWindow ? ChainWindow : nullptr;
				HostWindow = Confirmed;
				return Confirmed;
			}

			/**
			 * The window at the root of the viewport widget's parent chain, or null if the chain ends short of one, a
			 * widget on it is not visible, or the window cannot present. One pointer hop per ancestor.
			 */
			TSharedPtr<SWindow> FindPresentingAncestorWindow() const
			{
				for (TSharedPtr<SWidget> Widget = ViewportWidget.Pin(); Widget; Widget = Widget->GetParentWidget())
				{
					if (!Widget->GetVisibility().IsVisible())
					{
						return nullptr;
					}
					if (Widget->Advanced_IsWindow())
					{
						TSharedPtr<SWindow> Window = StaticCastSharedPtr<SWindow>(Widget);
						return CanWindowPresent(*Window) ? Window : nullptr;
					}
				}
				return nullptr;
			}

			FVector2D GetPositionInWindow(const SWindow& InWindow) const
			{
				const TSharedPtr<SViewport> PinnedWidget = ViewportWidget.Pin();
				if (!PinnedWidget)
				{
					return FVector2D::ZeroVector;
				}
				// Relative to the window, because moving the whole window does not move the crop rectangle.
				return FVector2D(PinnedWidget->GetTickSpaceGeometry().GetAbsolutePosition())
					- FVector2D(InWindow.GetTickSpaceGeometry().GetAbsolutePosition());
			}

			/** Whether the viewport's size, or its position in InWindow, differs from the rectangle the grabber crops. */
			bool HasGeometryChanged(const FSceneViewport& InViewport, const SWindow& InWindow) const
			{
				return InViewport.GetSizeXY() != GrabberViewportSize || !GetPositionInWindow(InWindow).Equals(GrabberPositionInWindow, 0.5);
			}

			void BuildGrabber(const TSharedRef<FSceneViewport>& InViewport, const TSharedRef<SWindow>& InWindow)
			{
				GrabberWindow = InWindow;
				GrabberViewportSize = InViewport->GetSizeXY();
				GrabberPositionInWindow = GetPositionInWindow(*InWindow);
				// A minimized viewport has no rectangle to crop; capture resumes on the rebuild once it has one.
				if (GrabberViewportSize.X <= 0 || GrabberViewportSize.Y <= 0)
				{
					return;
				}
				// FFrameGrabber looks the window up itself, with the same FindWidgetWindow that produced InWindow.
				Grabber = MakeUnique<FFrameGrabber>(InViewport, GrabberViewportSize, PF_B8G8R8A8, 3);
				Grabber->StartCapturingFrames();
#if WITH_DEV_AUTOMATION_TESTS
				++Counters.GrabberBuilds;
#endif
			}

			void RebuildGrabber(const TSharedRef<FSceneViewport>& InViewport, const TSharedRef<SWindow>& InWindow)
			{
				const FIntPoint PreviousSize = GrabberViewportSize;
				// Null once the previous window has closed, as a floating editor window does when it is docked back in.
				const TSharedPtr<SWindow> PreviousWindow = GrabberWindow.Pin();
				DrainGrabber(HeldFrames);
				BuildGrabber(InViewport, InWindow);

				if (!bWarnedWindowMove && PreviousWindow != InWindow)
				{
					bWarnedWindowMove = true;
					PendingWarnings.Add(TEXT("The viewport moved to another window while recording."));
				}

				const FIntPoint NewSize = GrabberViewportSize;
				const double InitialAspect = GetAspect(InitialViewportSize);
				const double NewAspect = GetAspect(NewSize);
				if (!bWarnedStretch && InitialAspect > 0.0 && NewAspect > 0.0 && FMath::Abs(NewAspect / InitialAspect - 1.0) > AspectTolerance)
				{
					bWarnedStretch = true;
					PendingWarnings.Add(FString::Printf(TEXT("The viewport was resized from %dx%d to %dx%d while recording; later frames are stretched to the original %dx%d."),
						PreviousSize.X, PreviousSize.Y, NewSize.X, NewSize.Y, OutputSize.X, OutputSize.Y));
				}
			}

			void CollectGrabberFrames(TArray<FRecordedFrame>& OutFrames)
			{
				if (!Grabber)
				{
					return;
				}
				for (FCapturedFrameData& Captured : Grabber->GetCapturedFrames())
				{
					const FTimePayload* Payload = Captured.GetPayload<FTimePayload>();
					if (!Payload || Captured.ColorBuffer.Num() != Captured.BufferSize.X * Captured.BufferSize.Y)
					{
						continue;
					}
					FRecordedFrame& Frame = OutFrames.AddDefaulted_GetRef();
					if (Captured.BufferSize == OutputSize)
					{
						Frame.Pixels = MoveTemp(Captured.ColorBuffer);
					}
					else
					{
						ResampleFrame(Captured.ColorBuffer, Captured.BufferSize, OutputSize, Frame.Pixels);
					}
					Frame.TimeSeconds = Payload->TimeSeconds;
				}
			}

			/** Stops the grabber, collects every frame it has resolved, then destroys it. */
			void DrainGrabber(TArray<FRecordedFrame>& OutFrames)
			{
				if (!Grabber)
				{
					return;
				}
				if (Grabber->IsCapturingFrames())
				{
					Grabber->StopCapturingFrames();
				}
				// The grabber reads each frame back on the render thread as its window presents, so one flush
				// settles every frame already presented. A frame requested this tick is presented only after this
				// tick, and so can never arrive while the game thread waits here: waiting longer drops nothing less.
				FlushRenderingCommands();
				CollectGrabberFrames(OutFrames);
				ShutdownGrabber();
			}

			void ShutdownGrabber()
			{
				if (!Grabber)
				{
					return;
				}
				Grabber->Shutdown();
				Grabber.Reset();
			}

#if WITH_EDITOR
			/** Removes the override SetEditorViewport added, once; a client that has gone away is left alone. */
			void RemoveRealtimeOverride()
			{
				if (const TSharedPtr<FEditorViewportClient> Client = RealtimeOverrideClient.Pin())
				{
					// Unchecked, since the user can clear overrides from the viewport's options menu while recording.
					Client->RemoveRealtimeOverride(GetRealtimeOverrideName(), false);
				}
				RealtimeOverrideClient.Reset();
			}
#endif

			TWeakPtr<FSceneViewport> Viewport;
			TWeakPtr<SViewport> ViewportWidget;
			/** ResolveHostWindow's cache, never a pin: the viewport can move to another window while recording. */
			TWeakPtr<SWindow> HostWindow;
			double LastHostWindowCheckSeconds = 0.0;
			/** Explicitly null for EditorViewport, which has no world to outlive. */
			TWeakObjectPtr<UWorld> World;
			TWeakObjectPtr<UGameViewportClient> GameViewportClient;
#if WITH_EDITOR
			/** Hosts the overlays for EditorViewport, level or asset editor alike. */
			TWeakPtr<SEditorViewport> EditorViewport;
			bool bRecordsEditorViewport = false;
			/**
			 * The client given the realtime override, held weakly by itself rather than through EditorViewport: an asset
			 * editor's toolkit can keep its client alive after the widget closes, and the override must not outlive capture.
			 */
			TWeakPtr<FEditorViewportClient> RealtimeOverrideClient;
#endif
			const FString ViewportName;

			const FIntPoint OutputSize;
			const FIntPoint InitialViewportSize;
			TUniquePtr<FFrameGrabber> Grabber;
			/**
			 * The window the grabber was last built against, kept through a drain while nothing presents the viewport.
			 * Starts as the window found at creation, so a recording started in a minimized window reports no move.
			 */
			TWeakPtr<SWindow> GrabberWindow;
#if WITH_DEV_AUTOMATION_TESTS
			FFrameSourceTestCounters Counters;
#endif
			FIntPoint GrabberViewportSize = FIntPoint::ZeroValue;
			FVector2D GrabberPositionInWindow = FVector2D::ZeroVector;

			/** Frames collected from a grabber torn down by a rebuild, returned by the next CollectFrames. */
			TArray<FRecordedFrame> HeldFrames;
			TArray<FString> PendingWarnings;
			bool bWarnedStretch = false;
			bool bWarnedWindowMove = false;
			bool bWarnedHidden = false;
			bool bStopped = false;
		};
	}

	FIntPoint ComputeRecordingOutputSize(FIntPoint ViewportSize, int32 MaxResolution, int32 CVarMax, TArray<FString>& OutWarnings)
	{
		if (ViewportSize.X <= 0 || ViewportSize.Y <= 0)
		{
			return FIntPoint::ZeroValue;
		}
		const int32 LongestEdge = FMath::Max(ViewportSize.X, ViewportSize.Y);
		const int32 Limit = FMath::Min(MaxResolution, CVarMax);
		FIntPoint Size = ViewportSize;
		if (LongestEdge > Limit)
		{
			// Integer arithmetic, so the longest edge lands on Limit exactly.
			Size.X = static_cast<int32>(static_cast<int64>(ViewportSize.X) * Limit / LongestEdge);
			Size.Y = static_cast<int32>(static_cast<int64>(ViewportSize.Y) * Limit / LongestEdge);
			// Scaling to the caller's own MaxResolution is what they asked for; only the configured cap overriding it is news.
			if (MaxResolution > CVarMax)
			{
				OutWarnings.Add(FString::Printf(TEXT("MaxResolution clamped from %d to %d by r.SceneCaptureToolset.MaxResolution."), MaxResolution, CVarMax));
			}
		}
		// Fitted inside the encoder's maximum keeping aspect, with whichever edge binds landing on it exactly.
		const bool bLandscape = Size.X >= Size.Y;
		const int64 LongEdge = bLandscape ? Size.X : Size.Y;
		const int64 ShortEdge = bLandscape ? Size.Y : Size.X;
		if (LongEdge > MaxEncoderLongEdge || ShortEdge > MaxEncoderShortEdge)
		{
			const FIntPoint Unclamped = Size;
			int64 FittedLong = MaxEncoderLongEdge;
			int64 FittedShort = ShortEdge * MaxEncoderLongEdge / LongEdge;
			if (LongEdge * MaxEncoderShortEdge < ShortEdge * MaxEncoderLongEdge)
			{
				FittedShort = MaxEncoderShortEdge;
				FittedLong = LongEdge * MaxEncoderShortEdge / ShortEdge;
			}
			Size = bLandscape
				? FIntPoint(static_cast<int32>(FittedLong), static_cast<int32>(FittedShort))
				: FIntPoint(static_cast<int32>(FittedShort), static_cast<int32>(FittedLong));
			OutWarnings.Add(FString::Printf(TEXT("The output size %dx%d was clamped to %dx%d, because %dx%d is the H.264 software encoder's maximum."),
				Unclamped.X, Unclamped.Y, Size.X & ~1, Size.Y & ~1, MaxEncoderLongEdge, MaxEncoderShortEdge));
		}
		// H.264 encodes 4:2:0, which needs even dimensions.
		Size.X &= ~1;
		Size.Y &= ~1;
		return Size;
	}

	TUniquePtr<IRecordingFrameSource> CreateViewportFrameSource(const FSceneCaptureRecordingOptions& Options, FIntPoint& OutOutputSize, FString& OutError)
	{
		check(IsInGameThread());
		OutOutputSize = FIntPoint::ZeroValue;

		// With latency, FFrameGrabber reads each frame back on a later present, so the last frames before a stop,
		// a hide or a resize never complete and its Shutdown waits for them forever.
		static IConsoleVariable* const FrameLatencyCVar = IConsoleManager::Get().FindConsoleVariable(TEXT("framegrabber.framelatency"));
		if (FrameLatencyCVar && FrameLatencyCVar->GetInt() > 0)
		{
			OutError = FString::Printf(TEXT("Viewport recording needs framegrabber.framelatency at 0; it is %d. Set it to 0 and start again."), FrameLatencyCVar->GetInt());
			return nullptr;
		}

		TSharedPtr<FSceneViewport> SceneViewport;
		UWorld* World = nullptr;
		UGameViewportClient* GameViewportClient = nullptr;
		FString ViewportName;
#if WITH_EDITOR
		TSharedPtr<SEditorViewport> EditorViewport;
#endif

		if (Options.Source == ESceneCaptureRecordingSource::GameViewport)
		{
			World = Options.World;
			if (!World)
			{
				OutError = TEXT("GameViewport recording needs World, a PIE or Game world from ListWorlds; World is null.");
				return nullptr;
			}
			if (!IsValid(World) || !GEngine || !GEngine->GetWorldContextFromWorld(World))
			{
				OutError = TEXT("GameViewport recording needs a live World; the given World is no longer in the engine's world list. Use a world from ListWorlds.");
				return nullptr;
			}
			if (World->WorldType != EWorldType::PIE && World->WorldType != EWorldType::Game)
			{
				OutError = FString::Printf(TEXT("GameViewport recording needs a PIE or Game world; World %s is of type %s. Use EditorViewport to record the level editor."),
					*World->GetMapName(), LexToString(World->WorldType));
				return nullptr;
			}
			GameViewportClient = World->GetGameViewport();
			const TSharedPtr<SViewport> GameViewportWidget = GameViewportClient ? GameViewportClient->GetGameViewportWidget() : nullptr;
			if (GameViewportWidget)
			{
				SceneViewport = StaticCastSharedPtr<FSceneViewport>(GameViewportWidget->GetViewportInterface().Pin());
			}
			if (!SceneViewport)
			{
				OutError = FString::Printf(TEXT("The %s world %s has no game viewport to record. Start PIE in a viewport or window, or run in Game mode."),
					LexToString(World->WorldType), *World->GetMapName());
				return nullptr;
			}
			ViewportName = FString::Printf(TEXT("%s game viewport (%s)"), LexToString(World->WorldType), *World->GetMapName());
		}
		else
		{
#if WITH_EDITOR
			if (!GIsEditor || IsRunningCommandlet())
			{
				OutError = TEXT("EditorViewport recording needs an interactive editor session.");
				return nullptr;
			}
			FResolvedEditorViewport Resolved;
			if (!ResolveEditorViewport(Options.ViewportId, Resolved, OutError))
			{
				return nullptr;
			}
			EditorViewport = MoveTemp(Resolved.Widget);
			SceneViewport = MoveTemp(Resolved.SceneViewport);
			ViewportName = MoveTemp(Resolved.DisplayName);
#else
			OutError = TEXT("EditorViewport recording is only available in the editor.");
			return nullptr;
#endif
		}

		if (!FApp::CanEverRender() || !FSlateApplication::IsInitialized())
		{
			OutError = TEXT("Viewport recording needs a rendering Slate host, and this session renders nothing (for example under -nullrhi).");
			return nullptr;
		}
		const TSharedPtr<SViewport> ViewportWidget = SceneViewport->GetViewportWidget().Pin();
		const TSharedPtr<SWindow> Window = ViewportWidget ? FSlateApplication::Get().FindWidgetWindow(ViewportWidget.ToSharedRef()) : nullptr;
		if (!ViewportWidget || !Window)
		{
			OutError = FString::Printf(TEXT("The viewport %s is not shown in any window, so there is nothing to record. A viewport in a background tab must be brought to the front first; ListEditorViewports reports bIsVisible."),
				*ViewportName);
			return nullptr;
		}
		const FIntPoint ViewportSize = SceneViewport->GetSizeXY();
		TArray<FString> Warnings;
		OutOutputSize = ComputeRecordingOutputSize(ViewportSize, Options.MaxResolution, GetMaxResolutionCVar(), Warnings);
		if (OutOutputSize.X < 2 || OutOutputSize.Y < 2)
		{
			// Rejected here as well as by the recorder, so no grabber is ever built with empty surfaces.
			OutError = FString::Printf(TEXT("The viewport is %dx%d, which at MaxResolution %d gives a %dx%d output, too small to encode; recordings need at least 2x2 pixels."),
				ViewportSize.X, ViewportSize.Y, Options.MaxResolution, OutOutputSize.X, OutOutputSize.Y);
			return nullptr;
		}

		TUniquePtr<FViewportFrameGrabberSource> Source = MakeUnique<FViewportFrameGrabberSource>(
			SceneViewport.ToSharedRef(), ViewportWidget.ToSharedRef(), Window.ToSharedRef(), OutOutputSize, MoveTemp(ViewportName), MoveTemp(Warnings));
		if (World)
		{
			Source->SetWorld(World, GameViewportClient);
		}
#if WITH_EDITOR
		if (EditorViewport)
		{
			Source->SetEditorViewport(EditorViewport.ToSharedRef());
		}
#endif
		Source->StartCapture();
		return Source;
	}
}

#undef LOCTEXT_NAMESPACE
