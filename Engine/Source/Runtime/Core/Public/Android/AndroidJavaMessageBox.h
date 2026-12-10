// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#if USE_ANDROID_JNI

#include "AndroidJava.h"

// Wrapper for com/epicgames/unreal/MessageBox*.java.
class FJavaAndroidMessageBox : public FJavaClassObject
{
public:
	FJavaAndroidMessageBox();
	void SetCaption(const FString & Text);
	void SetText(const FString & Text);
	void AddButton(const FString & Text);
	void Clear();
	int32 Show();

private:
	static FName GetClassName();

	FJavaClassMethod SetCaptionMethod;
	FJavaClassMethod SetTextMethod;
	FJavaClassMethod AddButtonMethod;
	FJavaClassMethod ClearMethod;
	FJavaClassMethod ShowMethod;
};

#endif