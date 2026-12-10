// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.


#include "TextToSpeechModule.h"
#include "TextToSpeechLog.h"
#include COMPILED_PLATFORM_HEADER(TextToSpeechFactory.h)

class FTextToSpeechModule : public ITextToSpeechModule
{
public:
	FTextToSpeechModule() = default;
	virtual ~FTextToSpeechModule() = default;
	// ITextToSpeechModule 
	virtual TSharedPtr<ITextToSpeechFactory> GetPlatformFactory() const override
	{
		return PlatformFactory;
	}
	virtual TSharedPtr<ITextToSpeechFactory> GetCustomFactory() const override
	{
		return CustomFactory;
	}
	virtual void SetCustomFactory(const TSharedRef<ITextToSpeechFactory>& InFactory) override
	{
		CustomFactory = InFactory;
	}
	// ~

	// IModuleInterface
	virtual void StartupModule() override
	{
		PlatformFactory = MakeShared<FPlatformTextToSpeechFactory>();
	}

	virtual void ShutdownModule() override
	{

	}
	// ~
private:
	TSharedPtr<ITextToSpeechFactory> PlatformFactory;
	TSharedPtr<ITextToSpeechFactory> CustomFactory;
};

DEFINE_LOG_CATEGORY(LogTextToSpeech);
IMPLEMENT_MODULE(FTextToSpeechModule, TextToSpeech)
