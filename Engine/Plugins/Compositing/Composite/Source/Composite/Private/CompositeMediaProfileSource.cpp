// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CompositeMediaProfileSource.h"

#include "CompositeMediaProfileConsumer.h"
#include "IMediaProfileModule.h"
#include "MediaTexture.h"
#include "Modules/ModuleManager.h"
#include "Profile/IMediaProfileManager.h"
#include "Profile/MediaProfile.h"
#include "Profile/MediaProfilePlaybackManager.h"

namespace UE::Composite::MediaProfileSource
{
	namespace Private
	{
		/**
		 * The active Media Profile, or null when there is none — including when the MediaProfile module is not
		 * loaded, which IMediaProfileManager::Get() asserts on instead. Composite cannot assume it is: this module
		 * loads at PostConfigInit and MediaProfile at Default, so a consumer's lifecycle hook can run in between,
		 * and the UObject purge on exit runs BeginDestroy on every consumer whether the phase was reached or not.
		 * An absent module means nothing was ever opened, so no profile is the right answer for both entry points.
		 */
		static UMediaProfile* GetActiveMediaProfile()
		{
			static const FName MediaProfileModuleName(TEXT("MediaProfile"));

			// Resolved per call: a module handle is exactly the thing that does not stay valid across a phase change.
			IMediaProfileModule* MediaProfileModule = FModuleManager::GetModulePtr<IMediaProfileModule>(MediaProfileModuleName);
			if (!MediaProfileModule)
			{
				return nullptr;
			}

			return MediaProfileModule->GetProfileManager().GetCurrentMediaProfile();
		}
	}

	void TryOpen(UTexture* InTexture, UObject* InConsumer)
	{
		UMediaTexture* MediaTexture = Cast<UMediaTexture>(InTexture);
		if (!MediaTexture)
		{
			return;
		}

		UMediaProfile* ActiveMediaProfile = Private::GetActiveMediaProfile();
		if (!ActiveMediaProfile)
		{
			return;
		}

		int32 MediaSourceIndex = INDEX_NONE;
		if (ActiveMediaProfile->GetPlaybackManager()->IsValidSourceMediaTexture(MediaTexture, MediaSourceIndex))
		{
			ActiveMediaProfile->GetPlaybackManager()->OpenSourceFromIndex(MediaSourceIndex, InConsumer);
		}
	}

	void TryClose(UObject* InConsumer)
	{
		UMediaProfile* ActiveMediaProfile = Private::GetActiveMediaProfile();
		if (!ActiveMediaProfile)
		{
			return;
		}

		UMediaProfilePlaybackManager::FCloseSourceArgs Args;
		Args.Consumer = InConsumer;

		ActiveMediaProfile->GetPlaybackManager()->CloseSourcesForConsumer(Args);
	}

	void RefreshOpenSources(UObject* InConsumer)
	{
		// The CDO and archetype templates must never open playback; only live instances do.
		if (!InConsumer || InConsumer->IsTemplate())
		{
			return;
		}

		const ICompositeMediaProfileConsumer* Consumer = Cast<ICompositeMediaProfileConsumer>(InConsumer);
		if (!Consumer)
		{
			return;
		}

		// Close this consumer's sources first, then open the currently-active set: this both starts
		// newly active sources and releases any it no longer reports (mode switch, cleared texture).
		// TryClose is keyed to InConsumer, so other objects' sources (and shared ones) are safe.
		TryClose(InConsumer);

		TArray<UTexture*> ActiveTextures;
		Consumer->GetActiveMediaProfileTextures(ActiveTextures);

		for (UTexture* ActiveTexture : ActiveTextures)
		{
			TryOpen(ActiveTexture, InConsumer);
		}
	}
}
