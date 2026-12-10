// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once
 
 #include "CoreTypes.h"
 #include "Containers/UnrealString.h"

 THIRD_PARTY_INCLUDES_START
 #include <jni.h>
 THIRD_PARTY_INCLUDES_END

/**
 * Google interface class with com.epicgames.unreal.GoogleLogin Java instance
 */
class FGoogleLoginWrapper
{
public:
	bool Init(const FString& ServerClientId, bool bRequestServerAuthCode);
	void Shutdown();

	bool Login(const TArray<FString>& ScopeFields);
	bool Logout();

private:
	jobject GoogleLoginInstance = nullptr;
	jmethodID InitMethod = nullptr;
	jmethodID LoginMethod = nullptr;
	jmethodID LogoutMethod = nullptr;
};
