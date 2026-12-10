// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#if USE_ANDROID_JNI
#include "Android/AndroidJavaEnv.h"

namespace UE::Jni
{
	struct FGestureManager: Java::Lang::FObject
	{
		static constexpr FAnsiStringView ClassName = "com/epicgames/unreal/GestureManager";

		static void JNICALL nativeGestureBegin(JNIEnv* env, jclass clazz, jint deviceId, jint gestureType, jfloat deltaX, jfloat deltaY);
		static void JNICALL nativeGestureUpdate(JNIEnv* env, jclass clazz, jint deviceId, jint gestureType, jfloat deltaX, jfloat deltaY);
		static void JNICALL nativeGestureEnd(JNIEnv* env, jclass clazz, jint deviceId, jint gestureType, jfloat deltaX, jfloat deltaY);

		static constexpr FNativeMethod NativeMethods[]
		{
			UE_JNI_NATIVE_METHOD(nativeGestureBegin),
			UE_JNI_NATIVE_METHOD(nativeGestureUpdate),
			UE_JNI_NATIVE_METHOD(nativeGestureEnd)
		};
	};

	template struct TInitialize<FGestureManager>;
}
#endif
