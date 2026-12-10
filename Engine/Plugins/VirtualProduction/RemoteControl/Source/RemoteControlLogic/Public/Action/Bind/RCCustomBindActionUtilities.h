// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Engine/Texture2D.h"
#include "Templates/SharedPointer.h"

struct FRemoteControlProperty;

namespace UE::RCCustomBindActionUtilities
{
	REMOTECONTROLLOGIC_API UTexture2D* LoadTextureFromPath(const FString& InPath);
	
	/**
	 * Loads the texture found at the specified path, and uses it to set a Texture value in the specified RC Property
	 * Useful e.g. for Custom External Texture Controller
	 */
	REMOTECONTROLLOGIC_API void SetTexturePropertyFromPath(const TSharedRef<FRemoteControlProperty>& InRemoteControlEntityAsProperty, const FString& InPath);
};
