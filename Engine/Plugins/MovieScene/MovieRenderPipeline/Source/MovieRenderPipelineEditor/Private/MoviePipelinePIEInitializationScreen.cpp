// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MoviePipelinePIEInitializationScreen.h"

#include "DynamicRHI.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformTime.h"
#include "Input/HittestGrid.h"
#include "Misc/CoreDelegates.h"
#include "Misc/OutputDevice.h"
#include "Misc/OutputDeviceRedirector.h"
#include "Misc/ScopeLock.h"
#include "Rendering/SlateDrawBuffer.h"
#include "Rendering/SlateRenderer.h"
#include "RenderingThread.h"
#include "Styling/AppStyle.h"
#include "Templates/UnrealTemplate.h"
#include "Types/PaintArgs.h"
#include "UObject/UObjectGlobals.h"
#include "Widgets/Images/SThrobber.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/SWindow.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "MoviePipelinePIEExecutor"

namespace UE::MovieRenderPipeline::Private
{
	static TAutoConsoleVariable<bool> CVarEnablePIEInitializationScreen(
		TEXT("MoviePipeline.PIE.EnableInitializationScreen"),
		true,
		TEXT("Whether the PIE executor displays and manually redraws an initialization overlay while render startup blocks the normal frame loop."),
		ECVF_Default);

	static constexpr int32 InitializationScreenOverlayZOrder = 1000;

	/**
	 * Uses game-thread log traffic as a heartbeat to pump the initialization screen while PIE boot work blocks.
	 * OnSyncLoadPackage and OnAsyncLoadingFlushUpdate were investigated to perform a similar function,
	 * but log traffic is a much more reliable heartbeat (despite it being a bit of a hack).
	 */
	class FInitializationScreenLogHeartbeat final : public FOutputDevice
	{
	public:
		explicit FInitializationScreenLogHeartbeat(FSimpleDelegate InPumpDelegate)
			: PumpDelegate(MoveTemp(InPumpDelegate))
		{
			GLog->AddOutputDevice(this);
		}

		virtual ~FInitializationScreenLogHeartbeat() override
		{
			if (GLog)
			{
				GLog->RemoveOutputDevice(this);
			}
		}

		/** Keep this device unbuffered so Serialize executes on the emitting thread. */
		virtual bool CanBeUsedOnMultipleThreads() const override { return true; }
		virtual bool CanBeUsedOnAnyThread() const override { return true; }

		virtual void Serialize(const TCHAR* V, ELogVerbosity::Type Verbosity, const FName& Category) override
		{
			// Only the game thread may pump Slate. Ignore log output emitted by the pump itself.
			if (!IsInGameThread() || bInPump)
			{
				return;
			}

			TGuardValue<bool> ReentrancyGuard(bInPump, true);
			PumpDelegate.ExecuteIfBound();
		}

	private:
		FSimpleDelegate PumpDelegate;
		bool bInPump = false;
	};
}

FMoviePipelinePIEInitializationScreen::~FMoviePipelinePIEInitializationScreen()
{
	Stop();
}

void FMoviePipelinePIEInitializationScreen::Start(const TSharedRef<SWindow>& InWindow, bool bInRenderingOffscreen)
{
	Stop();

	if (!UE::MovieRenderPipeline::Private::CVarEnablePIEInitializationScreen.GetValueOnGameThread() || bInRenderingOffscreen)
	{
		return;
	}

	WeakWindow = InWindow;

	// Keep initialization content Slate-only; the graph preview widget expects a fully initialized pipeline.
	const TSharedRef<SWidget> ForegroundWidget =
		SNew(SVerticalBox)
			+ SVerticalBox::Slot()
			.AutoHeight()
			.HAlign(HAlign_Center)
			.Padding(FMargin(0.f, 0.f, 0.f, 8.f))
			[
				SNew(SCircularThrobber)
				.NumPieces(8)
				.Period(0.75f)
				.Radius(16.f)
			]
			+ SVerticalBox::Slot()
			.AutoHeight()
			.HAlign(HAlign_Center)
			[
				SNew(STextBlock)
				.Text(LOCTEXT("MoviePipelineInitializationScreen_Initializing", "Initializing..."))
				.Justification(ETextJustify::Center)
				.ColorAndOpacity(FSlateColor(FLinearColor::White))
			];

	ContentWidget = SNew(SOverlay)
		+ SOverlay::Slot()
		.HAlign(HAlign_Fill)
		.VAlign(VAlign_Fill)
		[
			SNew(SBorder)
			.BorderImage(FAppStyle::GetBrush("WhiteBrush"))
			.BorderBackgroundColor(FLinearColor::Black)
		]
		+ SOverlay::Slot()
		.HAlign(HAlign_Center)
		.VAlign(VAlign_Center)
		[
			ForegroundWidget
		];

	InWindow->AddOverlaySlot(UE::MovieRenderPipeline::Private::InitializationScreenOverlayZOrder)
	[
		ContentWidget.ToSharedRef()
	];

	FSlateApplication::Get().ForceRedrawWindow(InWindow);

	LastPumpTime = 0.0;
	HittestGrid = MakeShared<FHittestGrid>();
	LogHeartbeat = MakeUnique<UE::MovieRenderPipeline::Private::FInitializationScreenLogHeartbeat>(
		FSimpleDelegate::CreateRaw(this, &FMoviePipelinePIEInitializationScreen::Pump));
	bIsActive = true;
}

void FMoviePipelinePIEInitializationScreen::Stop()
{
	bIsActive = false;
	LogHeartbeat.Reset();
	HittestGrid.Reset();

	if (ContentWidget.IsValid())
	{
		if (const TSharedPtr<SWindow> Window = WeakWindow.Pin())
		{
			Window->RemoveOverlaySlot(ContentWidget.ToSharedRef());
		}

		ContentWidget.Reset();
	}

	WeakWindow.Reset();
}

void FMoviePipelinePIEInitializationScreen::Pump()
{
	if (!bIsActive || !IsInGameThread() || !FSlateApplication::IsInitialized() || IsEngineExitRequested())
	{
		return;
	}

	if (IsGarbageCollecting())
	{
		return;
	}

	FSlateApplication& Slate = FSlateApplication::Get();
	if (Slate.IsTicking() || !Slate.CanDisplayWindows())
	{
		return;
	}

	// Throttle to ~20 Hz since log heartbeats can be very frequent.
	const double Now = FPlatformTime::Seconds();
	if (Now - LastPumpTime < 0.05)
	{
		return;
	}
	LastPumpTime = Now;

	Slate.Tick(ESlateTickType::Time);

	// End the submitted Slate frame, but do not Sync while running inside log serialization.
	if (Redraw())
	{
		ENQUEUE_RENDER_COMMAND(MRG_InitializationScreenEndFrame)([](FRHICommandListImmediate& RHICmdList)
		{
			RHICmdList.EndFrame();
		});
	}
}

bool FMoviePipelinePIEInitializationScreen::Redraw()
{
	const TSharedPtr<SWindow> Window = WeakWindow.Pin();
	if (!Window.IsValid() || !Window->IsVisible() || Window->IsWindowMinimized() || !ContentWidget.IsValid() || !HittestGrid.IsValid())
	{
		return false;
	}

	FSlateApplication& Slate = FSlateApplication::Get();
	FSlateRenderer* Renderer = Slate.GetRenderer();
	if (!Renderer || !GIsRHIInitialized || !GDynamicRHI || GDynamicRHI->RHIIsRenderingSuspended())
	{
		return false;
	}

	// Paint only the startup overlay; this avoids drawing the PIE viewport during load and works with modals.
	FScopedSwitchWorldHack SwitchWorld(Window);
	FScopeLock ScopeLock(Renderer->GetResourceCriticalSection());

	const float Scale = Slate.GetApplicationScale() * Window->GetDPIScaleFactor();
	const FVector2D DrawSize = Window->GetClientSizeInScreen() / Scale;
	const FGeometry WindowGeometry = FGeometry::MakeRoot(DrawSize, FSlateLayoutTransform(Scale));

	ContentWidget->SlatePrepass(Scale);

	HittestGrid->SetHittestArea(Window->GetPositionInScreen(), Window->GetClientSizeInScreen());
	HittestGrid->Clear();

	{
		FSlateRenderer::FScopedAcquireDrawBuffer ScopedDrawBuffer{ *Renderer };
		FSlateWindowElementList& ElementList = ScopedDrawBuffer.GetDrawBuffer().AddWindowElementList(Window.ToSharedRef());

		const FPaintArgs PaintArgs(nullptr, *HittestGrid, FVector2D::ZeroVector, Slate.GetCurrentTime(), Slate.GetDeltaTime());
		ContentWidget->Paint(PaintArgs, WindowGeometry, WindowGeometry.GetLayoutBoundingRect(), ElementList, 0, FWidgetStyle(), true);

		Renderer->DrawWindows(ScopedDrawBuffer.GetDrawBuffer());
	}

	return true;
}

#undef LOCTEXT_NAMESPACE
