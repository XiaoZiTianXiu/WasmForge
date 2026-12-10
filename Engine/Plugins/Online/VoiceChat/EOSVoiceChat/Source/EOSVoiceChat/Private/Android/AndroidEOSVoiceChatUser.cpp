// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AndroidEOSVoiceChatUser.h"

#if WITH_EOSVOICECHAT

void FAndroidEOSVoiceChatUser::SetSetting(const FString& Name, const FString& Value)
{
	if (Name == TEXT("BluetoothMicrophone"))
	{
		bEnableBluetoothMicrophone = FCString::ToBool(*Value);
		// TODO
	}
	else
	{
		FEOSVoiceChatUser::SetSetting(Name, Value);
	}
}

FString FAndroidEOSVoiceChatUser::GetSetting(const FString& Name)
{
	if (Name == TEXT("BluetoothMicrophone"))
	{
		return LexToString(bEnableBluetoothMicrophone);
	}
	else
	{
		return FEOSVoiceChatUser::GetSetting(Name);
	}
}

#endif // WITH_EOSVOICECHAT