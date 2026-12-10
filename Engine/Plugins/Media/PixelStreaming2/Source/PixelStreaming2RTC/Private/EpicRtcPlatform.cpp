// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "EpicRtcPlatform.h"

#if PLATFORM_ANDROID
	#include "Android/AndroidApplication.h"

	#if USE_ANDROID_JNI
		#include "Android/AndroidJNI.h"
        #include "Android/AndroidJavaEnv.h"
	#endif // USE_ANDROID_JNI

    namespace UE::PixelStreaming2
    {
        JavaVM* FEpicRtcAndroidPlatform::GetJavaVM() 
        {
            return GJavaVM;
        }
    }


    // WebRTC
	#include "sdk/android/native_api/base/init.h"
	#include "modules/utility/include/jvm_android.h"

    extern "C" void InitWebRTCOnAndroid(JavaVM* InJavaVM)
    {
        webrtc::InitAndroid(InJavaVM);
        webrtc::JVM::Initialize(InJavaVM);
    }
#endif // PLATFORM_ANDROID