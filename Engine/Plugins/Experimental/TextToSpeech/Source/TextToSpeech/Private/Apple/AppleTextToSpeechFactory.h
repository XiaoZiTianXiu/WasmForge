// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once
#include "CoreMinimal.h"
#include "GenericPlatform/ITextToSpeechFactory.h"

class FTextToSpeechBase;
/** The platform default text to speech factory for Apple. */
class FAppleTextToSpeechFactory : public ITextToSpeechFactory
{
public:
	FAppleTextToSpeechFactory() = default;
	virtual ~FAppleTextToSpeechFactory() = default;

	// ITextToSpeechFactory
	virtual TSharedRef<FTextToSpeechBase> Create() override;
	// ~
};
typedef FAppleTextToSpeechFactory FPlatformTextToSpeechFactory;
