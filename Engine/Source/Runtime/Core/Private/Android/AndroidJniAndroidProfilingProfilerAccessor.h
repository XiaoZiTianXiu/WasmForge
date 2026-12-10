// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#if USE_ANDROID_JNI
#include "Android/AndroidJavaEnv.h"

namespace UE::Jni::AndroidProfiling
{
	struct FProfilerAccessor: Java::Lang::FObject
	{
		static constexpr bool bIsOptional = true;
		
		static constexpr FAnsiStringView ClassName = "com/epicgames/unreal/androidprofiling/ProfilerAccessor";

		static void JNICALL nativeOnProfileFinish(JNIEnv* env, jclass clazz, jstring ProfileNameJava, jstring ProfileErrorJava, jstring ProfileFilepathJava);

		static constexpr FNativeMethod NativeMethods[]
		{
			UE_JNI_NATIVE_METHOD(nativeOnProfileFinish)
		};
	};
}

namespace UE::Jni
{
	template struct TInitialize<AndroidProfiling::FProfilerAccessor>;
}
#endif
