// Copyright Epic Games, Inc. All Rights Reserved.

#include "CoreMinimal.h"
#include "IMediaModule.h"
#include "IMediaPlayerFactory.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "Modules/ModuleInterface.h"
#include "Modules/ModuleManager.h"

#if PLATFORM_WASM
#include "IWasmBrowserMediaModule.h"
#endif

#define LOCTEXT_NAMESPACE "FWasmBrowserMediaFactoryModule"

namespace
{
	const FGuid GWasmBrowserMediaPluginGuid(0x5741534Du, 0x464F5247u, 0x454D4544u, 0x49413031u);
}

class FWasmBrowserMediaFactory final : public IMediaPlayerFactory
{
public:
	FWasmBrowserMediaFactory()
	{
		SupportedPlatforms.Add(TEXT("Wasm"));

		SupportedUriSchemes.Add(TEXT("http"));
		SupportedUriSchemes.Add(TEXT("https"));
		SupportedUriSchemes.Add(TEXT("file"));
		SupportedUriSchemes.Add(TEXT("blob"));
		SupportedUriSchemes.Add(TEXT("data"));

		SupportedFileExtensions.Add(TEXT("mp4"));
		SupportedFileExtensions.Add(TEXT("m4v"));
		SupportedFileExtensions.Add(TEXT("webm"));
		SupportedFileExtensions.Add(TEXT("ogv"));
		SupportedFileExtensions.Add(TEXT("mov"));
		SupportedFileExtensions.Add(TEXT("m3u8"));
		SupportedFileExtensions.Add(TEXT("mpd"));
	}

	virtual bool CanPlayUrl(const FString& Url, const IMediaOptions* Options, TArray<FText>* OutWarnings, TArray<FText>* OutErrors) const override
	{
		if (Url.IsEmpty())
		{
			return false;
		}

		FString Scheme;
		FString Location;
		if (!Url.Split(TEXT("://"), &Scheme, &Location, ESearchCase::CaseSensitive))
		{
			if (Url.StartsWith(TEXT("data:"), ESearchCase::IgnoreCase) || Url.StartsWith(TEXT("blob:"), ESearchCase::IgnoreCase))
			{
				return true;
			}
			// Relative or loose packaged path (e.g. Movies/Intro.mp4).
			const FString Ext = FPaths::GetExtension(Url).ToLower();
			return SupportedFileExtensions.Contains(Ext);
		}

		Scheme = Scheme.ToLower();
		if (!SupportedUriSchemes.Contains(Scheme))
		{
			return false;
		}

		if (Scheme == TEXT("blob") || Scheme == TEXT("data"))
		{
			return true;
		}

		FString PathPart = Location;
		int32 QueryIndex = INDEX_NONE;
		if (PathPart.FindChar(TEXT('?'), QueryIndex))
		{
			PathPart.LeftInline(QueryIndex, EAllowShrinking::No);
		}
		int32 FragmentIndex = INDEX_NONE;
		if (PathPart.FindChar(TEXT('#'), FragmentIndex))
		{
			PathPart.LeftInline(FragmentIndex, EAllowShrinking::No);
		}

		const FString Ext = FPaths::GetExtension(PathPart).ToLower();
		if (Ext.IsEmpty())
		{
			// Allow extensionless HTTP(S) streaming endpoints; warn if uncertain.
			return Scheme == TEXT("http") || Scheme == TEXT("https");
		}

		return SupportedFileExtensions.Contains(Ext);
	}

	virtual TSharedPtr<IMediaPlayer, ESPMode::ThreadSafe> CreatePlayer(IMediaEventSink& EventSink) override
	{
#if PLATFORM_WASM
		if (IWasmBrowserMediaModule* MediaModule = FModuleManager::LoadModulePtr<IWasmBrowserMediaModule>("WasmBrowserMedia"))
		{
			return MediaModule->CreatePlayer(EventSink);
		}
#endif
		return nullptr;
	}

	virtual FText GetDisplayName() const override
	{
		return LOCTEXT("MediaPlayerDisplayName", "Wasm Browser Media (<video>)");
	}

	virtual FName GetPlayerName() const override
	{
		static const FName PlayerName(TEXT("WasmBrowserMedia"));
		return PlayerName;
	}

	virtual FGuid GetPlayerPluginGUID() const override
	{
		return GWasmBrowserMediaPluginGuid;
	}

	virtual const TArray<FString>& GetSupportedPlatforms() const override
	{
		return SupportedPlatforms;
	}

	virtual bool SupportsFeature(EMediaFeature Feature) const override
	{
		return Feature == EMediaFeature::VideoSamples;
	}

	virtual TArray<FString> GetSupportedFileExtensions() const override
	{
		return SupportedFileExtensions;
	}

	virtual TArray<FString> GetSupportedUriSchemes() const override
	{
		return SupportedUriSchemes;
	}

private:
	TArray<FString> SupportedPlatforms;
	TArray<FString> SupportedUriSchemes;
	TArray<FString> SupportedFileExtensions;
};

class FWasmBrowserMediaFactoryModule final : public IModuleInterface
{
public:
	virtual void StartupModule() override
	{
		if (IMediaModule* MediaModule = FModuleManager::LoadModulePtr<IMediaModule>("Media"))
		{
			Factory = MakeUnique<FWasmBrowserMediaFactory>();
			MediaModule->RegisterPlayerFactory(*Factory);
		}
	}

	virtual void ShutdownModule() override
	{
		if (Factory.IsValid())
		{
			if (IMediaModule* MediaModule = FModuleManager::GetModulePtr<IMediaModule>("Media"))
			{
				MediaModule->UnregisterPlayerFactory(*Factory);
			}
			Factory.Reset();
		}
	}

private:
	TUniquePtr<FWasmBrowserMediaFactory> Factory;
};

#undef LOCTEXT_NAMESPACE

IMPLEMENT_MODULE(FWasmBrowserMediaFactoryModule, WasmBrowserMediaFactory)
