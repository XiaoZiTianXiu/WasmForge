// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

/**
	Concrete implementation of FAudioDevice for XAudio2

	See https://msdn.microsoft.com/en-us/library/windows/desktop/hh405049%28v=vs.85%29.aspx
*/

#include "AudioMixerPlatformXAudio2.h"
#include "AudioMixer.h"
#include "AudioDeviceNotificationSubsystem.h"
#include "Misc/ScopeRWLock.h"

#include <atomic>

#if PLATFORM_WINDOWS

#include "Microsoft/COMPointer.h"
#include "ScopedCom.h"					// FScopedComString

#include "Windows/AllowWindowsPlatformTypes.h"
THIRD_PARTY_INCLUDES_START
// Linkage for  Windows GUIDs included by Notification/DeviceInfoCache, otherwise they are extern.
#include <initguid.h>
THIRD_PARTY_INCLUDES_END
#include "Windows/HideWindowsPlatformTypes.h"

#include "WindowsMMNotificationClient.h"
#include "WindowsMMDeviceInfoCache.h"
#include "WindowsMMStringUtils.h"

namespace Audio
{	
	// Shared by every mixer of this backend. Device swaps run on other threads, so the pointer is only read or
	// written under its lock, and each user works on its own reference.
	static FCriticalSection WindowsNotificationClientLock;
	TSharedPtr<FWindowsMMNotificationClient> WindowsNotificationClient;

	static TSharedPtr<FWindowsMMNotificationClient> GetWindowsNotificationClient()
	{
		FScopeLock Lock(&WindowsNotificationClientLock);
		return WindowsNotificationClient;
	}

	static FString GetWindowsNotificationClientFriendlyName(const FString& InDeviceId)
	{
		const TSharedPtr<FWindowsMMNotificationClient> Client = GetWindowsNotificationClient();
		return Client.IsValid() ? Client->GetFriendlyName(InDeviceId) : FString();
	}

	// Called by the module's ShutdownModule, after every mixer of this backend has torn down and while COM is still
	// initialized. Left to static destruction, the client is released after shutdown has unloaded MMDevAPI, and the
	// IMMDeviceEnumerator call in its destructor faults.
	void ReleaseXAudio2NotificationClient()
	{
		TSharedPtr<FWindowsMMNotificationClient> Released;
		{
			FScopeLock Lock(&WindowsNotificationClientLock);
			Released = MoveTemp(WindowsNotificationClient);
		}

		// A device swap that outlived its mixer may still hold a reference. Give it a moment, so the client is destroyed
		// here, on the shutdown thread that owns its COM initialization, rather than on the swap's thread.
		for (int32 Attempt = 0; Released.IsValid() && !Released.IsUnique() && Attempt < 100; ++Attempt)
		{
			FPlatformProcess::Sleep(0.01f);
		}
		if (Released.IsValid() && !Released.IsUnique())
		{
			// Still in use: keep one reference for the rest of the process, so the last release can neither run on that
			// thread nor after shutdown has unloaded MMDevAPI, and shutdown never waits on it. The process is exiting; the
			// client is not reclaimed.
			new TSharedPtr<FWindowsMMNotificationClient>(MoveTemp(Released));
		}
		else if (Released.IsValid())
		{
			// The session callback holds its own reference on the client; drop it, or the client outlives this release.
			// Only now, with no other user left, so no session registration can be under way.
			Released->UnregisterForSessionNotifications();
		}
	}

	void RegisterForSessionEvents(const FString& InDeviceId)
	{
		if (const TSharedPtr<FWindowsMMNotificationClient> Client = GetWindowsNotificationClient())
		{
			Client->RegisterForSessionNotifications(InDeviceId);
		}
	}
	void UnregisterForSessionEvents()
	{
		if (const TSharedPtr<FWindowsMMNotificationClient> Client = GetWindowsNotificationClient())
		{
			Client->UnregisterForSessionNotifications();
		}
	}
		
	void FMixerPlatformXAudio2::RegisterDeviceChangedListener()
	{
		TSharedPtr<FWindowsMMNotificationClient> Client;
		{
			FScopeLock Lock(&WindowsNotificationClientLock);
			if (!WindowsNotificationClient.IsValid())
			{
				// Shared (This is a COM object, so we don't delete it, just derecement the ref counter).
				WindowsNotificationClient = TSharedPtr<FWindowsMMNotificationClient>(
					new FWindowsMMNotificationClient, 
					[](FWindowsMMNotificationClient* InPtr) { InPtr->ReleaseClient(); }
				);
			}
			Client = WindowsNotificationClient;
		}
		if (!DeviceInfoCache.IsValid())
		{
			// Setup device info cache.
			DeviceInfoCache = MakeUnique<FWindowsMMDeviceCache>();
			Client->RegisterDeviceChangedListener(static_cast<FWindowsMMDeviceCache*>(DeviceInfoCache.Get()));
		}

		Client->RegisterDeviceChangedListener(this);
	}

	void FMixerPlatformXAudio2::UnregisterDeviceChangedListener() 
	{
		const TSharedPtr<FWindowsMMNotificationClient> Client = GetWindowsNotificationClient();
		if (Client.IsValid())
		{
			if (DeviceInfoCache.IsValid())
			{
				// Unregister and kill cache.
				Client->UnRegisterDeviceDeviceChangedListener(static_cast<FWindowsMMDeviceCache*>(DeviceInfoCache.Get()));
				
				DeviceInfoCache.Reset();
			}
			
			Client->UnRegisterDeviceDeviceChangedListener(this);
		}
	}

	void FMixerPlatformXAudio2::OnDefaultCaptureDeviceChanged(const EAudioDeviceRole InAudioDeviceRole, const FString& DeviceId)
	{
		if (UAudioDeviceNotificationSubsystem* AudioDeviceNotifSubsystem = UAudioDeviceNotificationSubsystem::Get())
		{
			AudioDeviceNotifSubsystem->OnDefaultCaptureDeviceChanged(InAudioDeviceRole, DeviceId);
		}
	}

	void FMixerPlatformXAudio2::OnDefaultRenderDeviceChanged(const EAudioDeviceRole InAudioDeviceRole, const FString& DeviceId)
	{		
		// There's 3 defaults in windows (communications, console, multimedia). These technically can all be different devices.		
		// However the Windows UX only allows console+multimedia to be toggle as a pair. This means you get two notifications
		// for default device changing typically. To prevent a trouble trigger we only listen to "Console" here. For more information on 
		// device roles: https://docs.microsoft.com/en-us/windows/win32/coreaudio/device-roles
		
		if (InAudioDeviceRole == EAudioDeviceRole::Console)
		{
			UE_LOGF(LogAudioMixer, Display, "FMixerPlatformXAudio2: Changing default audio render device to new device: Role=%ls, DeviceName=%ls, InstanceID=%d", 
				Audio::ToString(InAudioDeviceRole), *GetWindowsNotificationClientFriendlyName(DeviceId), InstanceID);

			// Ignore if not listening for events. This means the user has specified a specific device
			// to use and is not interested in following the current system default device.
			if (GetIsListeningForDeviceEvents())
			{
				RequestDeviceSwap(DeviceId, /* force */true, TEXT("FMixerPlatformXAudio2::OnDefaultRenderDeviceChanged"));
			}
		}

		if (UAudioDeviceNotificationSubsystem* AudioDeviceNotifSubsystem = UAudioDeviceNotificationSubsystem::Get())
		{
			AudioDeviceNotifSubsystem->OnDefaultRenderDeviceChanged(InAudioDeviceRole, DeviceId);
		}
	}

	void FMixerPlatformXAudio2::OnDeviceAdded(const FString& DeviceId, bool bIsRenderDevice)
	{
		// Ignore changes in capture device.
		if (!bIsRenderDevice)
		{
			return;
		}
		
		// If the device that was added is our original device and our current device is NOT our original device, 
		// move our audio stream to this newly added device.
		const FString AudioDeviceId = GetOriginalAudioDeviceId();
		if (AudioStreamInfo.DeviceInfo.DeviceId != AudioDeviceId && DeviceId == AudioDeviceId)
		{
			UE_LOGF(LogAudioMixer, Display, "FMixerPlatformXAudio2: Original audio device re-added. Moving audio back to original audio device: DeviceName=%ls, bRenderDevice=%d, InstanceID=%d", 
				*GetWindowsNotificationClientFriendlyName(*AudioDeviceId), (int32)bIsRenderDevice, InstanceID);

			// Ignore if not listening for events. This means the user has specified a specific device
			// to use and is not interested in following the current system default device.
			if (GetIsListeningForDeviceEvents())
			{
				RequestDeviceSwap(AudioDeviceId, /*force */ true, TEXT("FMixerPlatformXAudio2::OnDeviceAdded"));
			}
		}

		if (UAudioDeviceNotificationSubsystem* AudioDeviceNotifSubsystem = UAudioDeviceNotificationSubsystem::Get())
		{
			AudioDeviceNotifSubsystem->OnDeviceAdded(DeviceId, bIsRenderDevice);
		}
	}

	void FMixerPlatformXAudio2::OnDeviceRemoved(const FString& DeviceId, bool bIsRenderDevice)
	{
		// Ignore changes in capture device.
		if (!bIsRenderDevice)
		{
			return;
		}
		
		// If the device we're currently using was removed... then switch to the new default audio device.
		if (AudioStreamInfo.DeviceInfo.DeviceId == DeviceId)
		{
			UE_LOGF(LogAudioMixer, Display, "FMixerPlatformXAudio2: Audio device removed [%ls], falling back to other windows default device. bIsRenderDevice=%d, InstanceID=%d", 
				*GetWindowsNotificationClientFriendlyName(DeviceId), (int32)bIsRenderDevice, InstanceID);

			// Ignore if not listening for events. This means the user has specified a specific device
			// to use and is not interested in following the current system default device.
			if (GetIsListeningForDeviceEvents())
			{
				RequestDeviceSwap(TEXT(""), /* force */ true, TEXT("FMixerPlatformXAudio2::OnDeviceRemoved"));
			}
		}

		if (UAudioDeviceNotificationSubsystem* AudioDeviceNotifSubsystem = UAudioDeviceNotificationSubsystem::Get())
		{
			AudioDeviceNotifSubsystem->OnDeviceRemoved(DeviceId, bIsRenderDevice);
		}
	}

	void FMixerPlatformXAudio2::OnDeviceStateChanged(const FString& DeviceId, const EAudioDeviceState InState, bool bIsRenderDevice)
	{
		// Ignore changes in capture device.
		if (!bIsRenderDevice)
		{
			return;
		}
		
		// If the device we're currently using was removed and it's not the system default... then switch to the new default audio device.
		// If it is the system default device, then OnDefaultRenderDeviceChanged() will be called to handle this.
		if (AudioStreamInfo.DeviceInfo.DeviceId == DeviceId && !AudioStreamInfo.DeviceInfo.bIsSystemDefault &&
			(InState == EAudioDeviceState::Disabled || InState == EAudioDeviceState::NotPresent || InState == EAudioDeviceState::Unplugged))
		{
			UE_LOGF(LogAudioMixer, Display, "FMixerPlatformXAudio2: Audio device not available [%ls], falling back to other windows default device. InState=%d, bIsRenderDevice=%d, InstanceID=%d", 
				*GetWindowsNotificationClientFriendlyName(DeviceId), (int32)InState, (int32)bIsRenderDevice, InstanceID);

			// Ignore if not listening for events. This means the user has specified a specific device
			// to use and is not interested in following the current system default device.
			if (GetIsListeningForDeviceEvents())
			{
				RequestDeviceSwap(TEXT(""), /* force */ true, TEXT("FMixerPlatformXAudio2::OnDeviceStateChanged"));
			}
		}

		if (UAudioDeviceNotificationSubsystem* AudioDeviceNotifSubsystem = UAudioDeviceNotificationSubsystem::Get())
		{
			AudioDeviceNotifSubsystem->OnDeviceStateChanged(DeviceId, InState, bIsRenderDevice);
		}
	}

	FString FMixerPlatformXAudio2::GetDeviceId() const
	{
		return AudioStreamInfo.DeviceInfo.DeviceId;
	}
}

//#include "Windows/HideWindowsPlatformAtomics.h"
//#include "Windows/HideWindowsPlatformTypes.h"

#else 
// Nothing for XBOXOne
namespace Audio
{
	void FMixerPlatformXAudio2::RegisterDeviceChangedListener() {}
	void FMixerPlatformXAudio2::UnregisterDeviceChangedListener() {}
	void FMixerPlatformXAudio2::OnDefaultCaptureDeviceChanged(const EAudioDeviceRole InAudioDeviceRole, const FString& DeviceId) {}
	void FMixerPlatformXAudio2::OnDefaultRenderDeviceChanged(const EAudioDeviceRole InAudioDeviceRole, const FString& DeviceId) {}
	void FMixerPlatformXAudio2::OnDeviceAdded(const FString& DeviceId, bool bIsRender) {}
	void FMixerPlatformXAudio2::OnDeviceRemoved(const FString& DeviceId, bool bIsRender) {}
	void FMixerPlatformXAudio2::OnDeviceStateChanged(const FString& DeviceId, const EAudioDeviceState InState, bool bIsRender){}
	FString FMixerPlatformXAudio2::GetDeviceId() const
	{
		return AudioStreamInfo.DeviceInfo.DeviceId;
	}
}
#endif

