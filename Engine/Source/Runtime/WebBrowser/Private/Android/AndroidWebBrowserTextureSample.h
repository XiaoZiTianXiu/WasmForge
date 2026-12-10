// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if USE_ANDROID_JNI

#include "WebBrowserTextureSample.h"
#include "Android/AndroidJava.h"
#include "Android/AndroidApplication.h"

class FAndroidWebBrowserTextureSample : public FWebBrowserTextureSample
{
public:
	FAndroidWebBrowserTextureSample()
		: FrameDataGlobalRef(nullptr)
	{
		InitJNIFields();
	}

	virtual ~FAndroidWebBrowserTextureSample()
	{
		ReleaseFrameData();
	}

	void InitializeFrameData(jobject InFrameData)
	{
		ReleaseFrameData();
		if (InFrameData != nullptr)
		{
			JNIEnv* JEnv = FAndroidApplication::GetJavaEnv();
			FrameDataGlobalRef = JEnv->NewGlobalRef(InFrameData);
			JEnv->DeleteLocalRef(InFrameData);
		}
	}

	jobject ExtractHardwareBuffer()
	{
		if (FrameDataGlobalRef == nullptr)
		{
			return nullptr;
		}
		JNIEnv* JEnv = FAndroidApplication::GetJavaEnv();
		return JEnv->GetObjectField(FrameDataGlobalRef, CachedHardwareBufferField);
	}

	void SetTexture(FTextureRHIRef InTexture)
	{
		Texture = InTexture;
	}

	void SetGPUFence(TRefCountPtr<FRHIGPUFence> InFence)
	{
		GPUFence = InFence;
	}

	virtual bool IsReadyForReuse() override
	{
		if (GPUFence.IsValid())
		{
			return GPUFence->Poll();
		}
		return true;
	}

	virtual void ShutdownPoolable() override
	{
		ReleaseFrameData();
		Texture = nullptr;
	}

	static jclass CachedFrameDataClass;
	static jmethodID CachedReleaseMethod;
	static jfieldID CachedHardwareBufferField;

private:
	static void InitJNIFields()
	{
		if (CachedReleaseMethod == nullptr)
		{
			CachedFrameDataClass = FAndroidApplication::FindJavaClassGlobalRef("com/epicgames/unreal/BitmapRenderer$FrameData");
			if (CachedFrameDataClass == nullptr)
			{
				return;
			}

			JNIEnv* JEnv = FAndroidApplication::GetJavaEnv();
			if (JEnv != nullptr)
			{
				CachedReleaseMethod = JEnv->GetMethodID(CachedFrameDataClass, "release", "()V");
				CachedHardwareBufferField = JEnv->GetFieldID(CachedFrameDataClass, "hardwareBuffer", "Landroid/hardware/HardwareBuffer;");
			}
		}
	}

	void ReleaseFrameData()
	{
		GPUFence = nullptr;
		if (FrameDataGlobalRef != nullptr)
		{
			JNIEnv* JEnv = FAndroidApplication::GetJavaEnv();
			if (JEnv != nullptr)
			{
				JEnv->CallVoidMethod(FrameDataGlobalRef, CachedReleaseMethod);
				JEnv->DeleteGlobalRef(FrameDataGlobalRef);
				if (JEnv->ExceptionCheck())
				{
					JEnv->ExceptionDescribe();
					JEnv->ExceptionClear();
				}
			}
			FrameDataGlobalRef = nullptr;
		}
	}

	jobject FrameDataGlobalRef;
	TRefCountPtr<FRHIGPUFence> GPUFence;
};

class FAndroidWebBrowserTextureSamplePool : public TMediaObjectPool<FAndroidWebBrowserTextureSample> {};

#endif // USE_ANDROID_JNI
