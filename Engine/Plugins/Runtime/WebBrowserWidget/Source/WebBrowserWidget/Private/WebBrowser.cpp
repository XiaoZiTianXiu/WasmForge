// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "WebBrowser.h"
#include "SWebBrowser.h"
#include "IWebBrowserWindow.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Text/STextBlock.h"
#include "WebBrowserModule.h"
#include "Engine/Texture.h"

#if PLATFORM_WASM
#include "WasmWebBrowserProvider.h"
#include "Features/IModularFeatures.h"
#endif

#if WITH_EDITOR
#endif

#define LOCTEXT_NAMESPACE "WebBrowser"

/////////////////////////////////////////////////////
// UWebBrowser

UWebBrowser::UWebBrowser(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
	, bCaptureToTextureFor3D(false)
{
	bIsVariable = true;
	
	// we keep a hard reference here to tell the cooker to make sure to cook these assets
	// when we use a WebBrowserWidget, otherwise the 3D/indirect rendered web browser will not display.
	DefaultMaterial = IWebBrowserModule::Get().GetSingleton()->GetDefaultMaterial();
	DefaultTranslucentMaterial = IWebBrowserModule::Get().GetSingleton()->GetDefaultTranslucentMaterial();
}

void UWebBrowser::LoadURL(FString NewURL)
{
	if ( WebBrowserWidget.IsValid() )
	{
		return WebBrowserWidget->LoadURL(NewURL);
	}
}

void UWebBrowser::LoadString(FString Contents, FString DummyURL)
{
	if ( WebBrowserWidget.IsValid() )
	{
		return WebBrowserWidget->LoadString(Contents, DummyURL);
	}
}

void UWebBrowser::ExecuteJavascript(const FString& ScriptText)
{
	if (WebBrowserWidget.IsValid())
	{
		return WebBrowserWidget->ExecuteJavascript(ScriptText);
	}
}

FText UWebBrowser::GetTitleText() const
{
	if ( WebBrowserWidget.IsValid() )
	{
		return WebBrowserWidget->GetTitleText();
	}

	return FText::GetEmpty();
}

FString UWebBrowser::GetUrl() const
{
	if (WebBrowserWidget.IsValid())
	{
		return WebBrowserWidget->GetUrl();
	}

	return FString();
}

void UWebBrowser::SetCaptureToTextureFor3D(bool bEnable)
{
	bCaptureToTextureFor3D = bEnable;
#if PLATFORM_WASM
	if (TSharedPtr<IWebBrowserWindow> Inner = WasmInnerBrowserWindow.Pin())
	{
		auto& Features = IModularFeatures::Get();
		if (Features.IsModularFeatureAvailable(IWasmWebBrowserProvider::FeatureName()))
		{
			auto& Provider = Features.GetModularFeature<IWasmWebBrowserProvider>(IWasmWebBrowserProvider::FeatureName());
			const bool bWantForced3D = (bCaptureToTextureFor3D || BrowserTexture != nullptr);
			if (bWantForced3D)
			{
				bWasmForced3DMode = true;
				Provider.SetBrowserMode(Inner, EWasmWebBrowserMode::TextureCapture3D);
			}
			else if (bWasmForced3DMode)
			{
				bWasmForced3DMode = false;
				Provider.SetBrowserMode(Inner, EWasmWebBrowserMode::Auto);
			}
		}
	}
#endif
}

UTexture* UWebBrowser::GetBrowserTexture() const
{
#if PLATFORM_WASM
	if (!BrowserTexture && !IsDesignTime() && IsInGameThread())
	{
		if (!WebBrowserWidget.IsValid())
		{
			const_cast<UWebBrowser*>(this)->TakeWidget();
		}
		auto& Features = IModularFeatures::Get();
		if (Features.IsModularFeatureAvailable(IWasmWebBrowserProvider::FeatureName()))
		{
			auto& Provider = Features.GetModularFeature<IWasmWebBrowserProvider>(IWasmWebBrowserProvider::FeatureName());
			UWebBrowser* MutableThis = const_cast<UWebBrowser*>(this);
			if (TSharedPtr<IWebBrowserWindow> Inner = WasmInnerBrowserWindow.Pin())
			{
				MutableThis->BrowserTexture = Provider.GetOrCreateBrowserTexture(Inner, MutableThis);
			}
			else
			{
				MutableThis->BrowserTexture = Provider.CreateBrowserTexture(MutableThis);
			}
		}
	}
	if (BrowserTexture)
	{
		if (TSharedPtr<IWebBrowserWindow> Inner = WasmInnerBrowserWindow.Pin())
		{
			auto& Features = IModularFeatures::Get();
			if (Features.IsModularFeatureAvailable(IWasmWebBrowserProvider::FeatureName()))
			{
				auto& Provider = Features.GetModularFeature<IWasmWebBrowserProvider>(IWasmWebBrowserProvider::FeatureName());
				Provider.BindBrowserTexture(Inner, BrowserTexture.Get());
			}
		}
	}
#endif
	return BrowserTexture.Get();
}

void UWebBrowser::ReleaseSlateResources(bool bReleaseChildren)
{
	Super::ReleaseSlateResources(bReleaseChildren);

	WasmInnerBrowserWindow.Reset();
	WebBrowserWidget.Reset();
}

TSharedRef<SWidget> UWebBrowser::RebuildWidget()
{
	if ( IsDesignTime() )
	{
		return SNew(SBox)
			.HAlign(HAlign_Center)
			.VAlign(VAlign_Center)
			[
				SNew(STextBlock)
				.Text(LOCTEXT("Web Browser", "Web Browser"))
			];
	}
	else
	{
#if PLATFORM_WASM
		FWasmWebBrowserCreateScope CreateScope(
			(bCaptureToTextureFor3D || BrowserTexture != nullptr)
			? EWasmWebBrowserMode::TextureCapture3D
			: EWasmWebBrowserMode::Auto);
		bWasmForced3DMode = (bCaptureToTextureFor3D || BrowserTexture != nullptr);
		const bool bShowInitialThrobber = false;
#else
		const bool bShowInitialThrobber = true;
#endif
		WebBrowserWidget = SNew(SWebBrowser)
			.InitialURL(InitialURL)
			.ShowControls(false)
			.ShowInitialThrobber(bShowInitialThrobber)
			.SupportsTransparency(bSupportsTransparency)
			.OnUrlChanged(BIND_UOBJECT_DELEGATE(FOnTextChanged, HandleOnUrlChanged))
			.OnBeforePopup(BIND_UOBJECT_DELEGATE(FOnBeforePopupDelegate, HandleOnBeforePopup))
			.OnConsoleMessage(BIND_UOBJECT_DELEGATE(FOnConsoleMessageDelegate, HandleOnConsoleMessage));

#if PLATFORM_WASM
		WasmInnerBrowserWindow = CreateScope.CreatedInnerWindow;
		if (BrowserTexture)
		{
			if (TSharedPtr<IWebBrowserWindow> Inner = WasmInnerBrowserWindow.Pin())
			{
				auto& Features = IModularFeatures::Get();
				if (Features.IsModularFeatureAvailable(IWasmWebBrowserProvider::FeatureName()))
				{
					auto& Provider = Features.GetModularFeature<IWasmWebBrowserProvider>(IWasmWebBrowserProvider::FeatureName());
					Provider.BindBrowserTexture(Inner, BrowserTexture.Get());
				}
			}
		}
#endif

		return WebBrowserWidget.ToSharedRef();
	}
}

void UWebBrowser::SynchronizeProperties()
{
	Super::SynchronizeProperties();

#if PLATFORM_WASM
	if (TSharedPtr<IWebBrowserWindow> Inner = WasmInnerBrowserWindow.Pin())
	{
		auto& Features = IModularFeatures::Get();
		if (Features.IsModularFeatureAvailable(IWasmWebBrowserProvider::FeatureName()))
		{
			auto& Provider = Features.GetModularFeature<IWasmWebBrowserProvider>(IWasmWebBrowserProvider::FeatureName());
			const bool bWantForced3D = (bCaptureToTextureFor3D || BrowserTexture != nullptr);
			if (bWantForced3D)
			{
				bWasmForced3DMode = true;
				Provider.SetBrowserMode(Inner, EWasmWebBrowserMode::TextureCapture3D);
			}
			else if (bWasmForced3DMode)
			{
				bWasmForced3DMode = false;
				Provider.SetBrowserMode(Inner, EWasmWebBrowserMode::Auto);
			}
		}
	}
#endif
}

void UWebBrowser::HandleOnUrlChanged(const FText& InText)
{
	OnUrlChanged.Broadcast(InText);
}

void UWebBrowser::HandleOnConsoleMessage(const FString& Message, const FString& Source, int32 Line, EWebBrowserConsoleLogSeverity Severity)
{
	OnConsoleMessage.Broadcast(Message, Source, Line);
}

bool UWebBrowser::HandleOnBeforePopup(FString URL, FString Frame)
{
	if (OnBeforePopup.IsBound())
	{
		if (IsInGameThread())
		{
			OnBeforePopup.Broadcast(URL, Frame);
		}
		else
		{
			// Retry on the GameThread.
			TWeakObjectPtr<UWebBrowser> WeakThis = this;
			FFunctionGraphTask::CreateAndDispatchWhenReady([WeakThis, URL, Frame]()
			{
				if (WeakThis.IsValid())
				{
					WeakThis->HandleOnBeforePopup(URL, Frame);
				}
			}, TStatId(), nullptr, ENamedThreads::GameThread);
		}

		return true;
	}

	return false;
}

#if WITH_EDITOR

const FText UWebBrowser::GetPaletteCategory()
{
	return LOCTEXT("Experimental", "Experimental");
}

#endif

/////////////////////////////////////////////////////

#undef LOCTEXT_NAMESPACE
