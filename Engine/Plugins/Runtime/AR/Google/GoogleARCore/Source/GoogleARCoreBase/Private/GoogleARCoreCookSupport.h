// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#if WITH_EDITORONLY_DATA
#include "ARSessionConfigCookSupport.h"

class FGoogleARCoreSessionConfigCookSupport : public IARSessionConfigCookSupport
{
public:
	static bool SaveTextureToPNG(class UTexture2D *Tex, const FString &Filename);
#if PLATFORM_LINUX || PLATFORM_MAC
	static bool PlatformSetExecutable(const TCHAR* Filename, bool bIsExecutable);
#endif

	void RegisterModuleFeature();
	void UnregisterModuleFeature();

	virtual void OnSerializeSessionConfig(UARSessionConfig* SessionConfig, FArchive& Ar, TArray<uint8>& SerializedARCandidateImageDatabase) override;
};
#endif
