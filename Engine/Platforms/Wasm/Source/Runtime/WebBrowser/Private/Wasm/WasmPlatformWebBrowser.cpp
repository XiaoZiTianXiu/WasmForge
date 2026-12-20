// Copyright Epic Games, Inc. All Rights Reserved.

#include "WasmPlatformWebBrowser.h"
#include "Features/IModularFeatures.h"
#include "Framework/Application/SlateApplication.h"
#include "Rendering/DrawElements.h"
#include "WebBrowserViewport.h"
#include "Widgets/SWindow.h"

#if WITH_ENGINE
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#endif

namespace
{
	FWasmWebBrowserCreateScope* GActiveCreateScope = nullptr;

	IWasmWebBrowserProvider* FindWasmProvider()
	{
		auto& Features = IModularFeatures::Get();
		if (Features.IsModularFeatureAvailable(IWasmWebBrowserProvider::FeatureName()))
		{
			return &Features.GetModularFeature<IWasmWebBrowserProvider>(IWasmWebBrowserProvider::FeatureName());
		}
		return nullptr;
	}

	bool ShouldUseDomIframeForWindow(const SWindow* PaintWindow)
	{
		if (!PaintWindow || PaintWindow->IsVirtualWindow())
		{
			return false;
		}
		const TSharedPtr<const FGenericWindow> NativeWindow = PaintWindow->GetNativeWindow();
		if (NativeWindow.IsValid() && NativeWindow->IsRenderingOffScreen())
		{
			return false;
		}
#if WITH_ENGINE
		if (GEngine && GEngine->GameViewport && GEngine->GameViewport->GetWindow().IsValid())
		{
			return PaintWindow == GEngine->GameViewport->GetWindow().Get();
		}
#endif
		return true;
	}

	// World-space widget windows need not have a native OS window or a DPI scale.
	class FWasmBrowserViewport final : public FWebBrowserViewport
	{
	public:
		explicit FWasmBrowserViewport(TSharedRef<IWebBrowserWindow> Window)
			: FWebBrowserViewport(Window), Browser(Window) {}

		virtual void Tick(const FGeometry& Geometry, double, float) override
		{
			const FVector2D Size = Geometry.GetLocalSize();
			Browser->SetViewportSize(FIntPoint(FMath::RoundToInt(Size.X), FMath::RoundToInt(Size.Y)));
			Browser->CheckTickActivity();
		}

	private:
		TSharedRef<IWebBrowserWindow> Browser;
	};

	// SViewport stores only a weak interface reference. Own it in the widget, not in the
	// browser window (the interface owns that window, which would form a reference cycle).
	class SWasmBrowserViewportWidget final : public SViewport
	{
	public:
		SLATE_BEGIN_ARGS(SWasmBrowserViewportWidget) : _UseTransparency(false) {}
			SLATE_ARGUMENT(bool, UseTransparency)
		SLATE_END_ARGS()

		void Construct(const FArguments& Args, TSharedRef<IWebBrowserWindow> Window, TSharedPtr<IWebBrowserWindow> InInnerWindow)
		{
			InnerWindow = MoveTemp(InInnerWindow);
			OwnedViewport = MakeShared<FWasmBrowserViewport>(Window);
			SViewport::Construct(SViewport::FArguments()
				.EnableGammaCorrection(false)
				.EnableBlending(Args._UseTransparency)
				.IgnoreTextureAlpha(!Args._UseTransparency)
				.ViewportInterface(OwnedViewport));
		}

		virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
			FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const override
		{
			IWasmWebBrowserProvider* Provider = FindWasmProvider();
			if (Provider && InnerWindow.IsValid())
			{
				SWindow* PaintWindow = OutDrawElements.GetPaintWindow();
				EWasmWebBrowserMode Mode = Provider->GetBrowserMode(InnerWindow);
				if (Mode == EWasmWebBrowserMode::Auto)
				{
					Mode = ShouldUseDomIframeForWindow(PaintWindow)
						? EWasmWebBrowserMode::DomIframe2D
						: EWasmWebBrowserMode::TextureCapture3D;
					Provider->SetBrowserMode(InnerWindow, Mode);
				}

				if (Mode == EWasmWebBrowserMode::DomIframe2D)
				{
					const FSlateRenderTransform& Transform = AllottedGeometry.GetAccumulatedRenderTransform();
					const FVector2f TopLeft = Transform.TransformPoint(FVector2f::ZeroVector);
					const FVector2f BottomRight = Transform.TransformPoint(AllottedGeometry.GetLocalSize());
					const float Width = FMath::Max(0.0f, BottomRight.X - TopLeft.X);
					const float Height = FMath::Max(0.0f, BottomRight.Y - TopLeft.Y);
					const float DPIScale = (PaintWindow && PaintWindow->GetNativeWindow().IsValid())
						? PaintWindow->GetNativeWindow()->GetDPIScaleFactor()
						: 1.0f;
					const bool bVisible = !MyCullingRect.IsEmpty() && Width >= 1.0f && Height >= 1.0f;
					Provider->SetOverlayGeometry(InnerWindow, bVisible, static_cast<float>(TopLeft.X), static_cast<float>(TopLeft.Y), Width, Height, DPIScale);
					// Skip SViewport::OnPaint in 2D DOM mode so Slate does not draw a black box behind the live iframe.
					return SCompoundWidget::OnPaint(Args, AllottedGeometry, MyCullingRect, OutDrawElements, LayerId, InWidgetStyle, bParentEnabled);
				}

				Provider->SetOverlayGeometry(InnerWindow, false, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f);
			}

			return SViewport::OnPaint(Args, AllottedGeometry, MyCullingRect, OutDrawElements, LayerId, InWidgetStyle, bParentEnabled);
		}

	private:
		TSharedPtr<IWebBrowserWindow> InnerWindow;
		TSharedPtr<ISlateViewport> OwnedViewport;
	};
}

FWasmWebBrowserCreateScope::FWasmWebBrowserCreateScope(EWasmWebBrowserMode InMode)
	: Mode(InMode)
	, PreviousScope(GActiveCreateScope)
{
	GActiveCreateScope = this;
}

FWasmWebBrowserCreateScope::~FWasmWebBrowserCreateScope()
{
	GActiveCreateScope = PreviousScope;
}

FWasmWebBrowserCreateScope* FWasmWebBrowserCreateScope::GetActiveScope()
{
	return GActiveCreateScope;
}

FWebBrowserWindow::FWebBrowserWindow(const FString& URL, const TOptional<FString>& Contents, bool bShowErrorMessage, bool bThumbMouseButtonNavigation, bool bTransparent)
	: bUseTransparency(bTransparent)
{
	if (IWasmWebBrowserProvider* Provider = FindWasmProvider())
	{
		FWasmBrowserWindowCreateParams Params;
		Params.InitialURL = URL;
		Params.ContentsToLoad = Contents;
		Params.bShowErrorMessage = bShowErrorMessage;
		Params.bThumbMouseButtonNavigation = bThumbMouseButtonNavigation;
		Params.bUseTransparency = bTransparent;
		if (FWasmWebBrowserCreateScope* Scope = FWasmWebBrowserCreateScope::GetActiveScope())
		{
			Params.Mode = Scope->Mode;
		}
		Inner = Provider->Create(Params);
		if (FWasmWebBrowserCreateScope* Scope = FWasmWebBrowserCreateScope::GetActiveScope())
		{
			Scope->CreatedInnerWindow = Inner;
		}
	}
	else
	{
		Inner = MakeShared<FWasmWebBrowserWindowBase>();
		UE_LOG(LogTemp, Warning, TEXT("Wasm Web Browser backend unavailable: enable the Web Browser plugin."));
	}
}

TSharedRef<SViewport> FWebBrowserWindow::CreateWidget()
{
	return SNew(SWasmBrowserViewportWidget, AsShared(), Inner).UseTransparency(bUseTransparency);
}
