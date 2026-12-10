// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AudioCaptureCoreLog.h"
#include "AudioCaptureDeviceInterface.h"
#include "AudioCaptureSDL.h"
#include "Features/IModularFeatures.h"
#include "Modules/ModuleManager.h"

#if WITH_AUDIOCAPTURE_SDL
#include "Linux/LinuxPlatformApplicationMisc.h"

THIRD_PARTY_INCLUDES_START
#include <SDL3/SDL.h>
THIRD_PARTY_INCLUDES_END
#endif // WITH_AUDIOCAPTURE_SDL

namespace Audio
{
	class FAudioCaptureSDLFactory : public IAudioCaptureFactory
	{
	public:
		virtual TUniquePtr<IAudioCaptureStream> CreateNewAudioCaptureStream() override
		{
			return TUniquePtr<IAudioCaptureStream>(new FAudioCaptureSDLStream());
		}
	};

	class FAudioCaptureSDLModule : public IModuleInterface
	{
	private:
		FAudioCaptureSDLFactory Factory;
#if WITH_AUDIOCAPTURE_SDL
		bool bOwnsSDLAudioSubsystem = false;
#endif // WITH_AUDIOCAPTURE_SDL

	public:
		virtual void StartupModule() override
		{
#if WITH_AUDIOCAPTURE_SDL
			// Cooperate with AudioMixerSDL and VoiceCaptureSDL: only init SDL_INIT_AUDIO if nobody else has.
			const bool bAlreadyInited = SDL_WasInit(SDL_INIT_AUDIO) != 0;
			if (!bAlreadyInited)
			{
				FLinuxPlatformApplicationMisc::ApplySDLAudioDriverHint();
				bOwnsSDLAudioSubsystem = SDL_InitSubSystem(SDL_INIT_AUDIO);
				if (!bOwnsSDLAudioSubsystem)
				{
					UE_LOGF(LogAudioCaptureCore, Warning, "AudioCaptureSDL: SDL_InitSubSystem(SDL_INIT_AUDIO) failed: %s", SDL_GetError());
					return;
				}
			}
			const char* CurrentDriver = SDL_GetCurrentAudioDriver();
			UE_LOGF(LogAudioCaptureCore, Verbose, "AudioCaptureSDL: module startup (audio_already_inited=%d, owns_subsystem=%d, driver=%s)",
				bAlreadyInited ? 1 : 0,
				bOwnsSDLAudioSubsystem ? 1 : 0,
				(CurrentDriver != nullptr) ? CurrentDriver : "<null>");
#endif // WITH_AUDIOCAPTURE_SDL
			IModularFeatures::Get().RegisterModularFeature(IAudioCaptureFactory::GetModularFeatureName(), &Factory);
		}

		virtual void ShutdownModule() override
		{
			IModularFeatures::Get().UnregisterModularFeature(IAudioCaptureFactory::GetModularFeatureName(), &Factory);
#if WITH_AUDIOCAPTURE_SDL
			if (bOwnsSDLAudioSubsystem)
			{
				SDL_QuitSubSystem(SDL_INIT_AUDIO);
				bOwnsSDLAudioSubsystem = false;
			}
#endif // WITH_AUDIOCAPTURE_SDL
		}
	};
} // namespace Audio

IMPLEMENT_MODULE(Audio::FAudioCaptureSDLModule, AudioCaptureSDL)
