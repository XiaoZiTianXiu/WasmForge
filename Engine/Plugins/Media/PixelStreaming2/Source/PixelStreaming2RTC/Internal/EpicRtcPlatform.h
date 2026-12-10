// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "epic_rtc/core/platform.h"

#if PLATFORM_ANDROID
	
    #include "Android/AndroidApplication.h"
    
	#if USE_ANDROID_JNI
		#include "Android/AndroidJNI.h"
	#endif // USE_ANDROID_JNI

    namespace UE::PixelStreaming2
    {
        class FEpicRtcAndroidPlatform : public EpicRtcAndroidPlatformInterface
        {
            PIXELSTREAMING2RTC_API virtual JavaVM* GetJavaVM() override;
            
            virtual ~FEpicRtcAndroidPlatform() = default;
        };
    }
    
#endif // PLATFORM_ANDROID
