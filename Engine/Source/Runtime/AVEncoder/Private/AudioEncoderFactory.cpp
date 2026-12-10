// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AudioEncoderFactory.h"
#include "AVEncoder.h"

#if PLATFORM_WINDOWS
#include "Encoders/WmfAudioEncoder.h"
#endif

namespace AVEncoder
{
	bool GDefaultFactoriesRegistered = false;
	void RegisterDefaultFactories();

	void DoDefaultRegistration()
	{
		if (GDefaultFactoriesRegistered)
			return;
		RegisterDefaultFactories();
	}

	PRAGMA_DISABLE_DEPRECATION_WARNINGS
	TArray<FAudioEncoderFactory*> FAudioEncoderFactory::Factories;
	PRAGMA_ENABLE_DEPRECATION_WARNINGS

	PRAGMA_DISABLE_DEPRECATION_WARNINGS
	void FAudioEncoderFactory::RegisterFactory(FAudioEncoderFactory& Factory)
	PRAGMA_ENABLE_DEPRECATION_WARNINGS
	{
		DoDefaultRegistration();

		Factories.AddUnique(&Factory);
	}

	PRAGMA_DISABLE_DEPRECATION_WARNINGS
	void FAudioEncoderFactory::UnregisterFactory(FAudioEncoderFactory& Factory)
	PRAGMA_ENABLE_DEPRECATION_WARNINGS
	{
		Factories.Remove(&Factory);
	}

	PRAGMA_DISABLE_DEPRECATION_WARNINGS
	FAudioEncoderFactory* FAudioEncoderFactory::FindFactory(const FString& Codec)
	PRAGMA_ENABLE_DEPRECATION_WARNINGS
	{
		DoDefaultRegistration();

		for (auto&& Factory : Factories)
		{
			if (Factory->GetSupportedCodecs().Find(Codec) != INDEX_NONE)
			{
				return Factory;
			}
		}

		return nullptr;
	}

	PRAGMA_DISABLE_DEPRECATION_WARNINGS
	const TArray<FAudioEncoderFactory*> FAudioEncoderFactory::GetAllFactories()
	PRAGMA_ENABLE_DEPRECATION_WARNINGS
	{
		DoDefaultRegistration();

		return Factories;
	}

	void RegisterDefaultFactories()
	{
		// We need to set this at the top, otherwise RegisterFactory will call this recursively
		GDefaultFactoriesRegistered = true;

#if PLATFORM_WINDOWS
		// Generic Windows/XBox Wmf encoder
		PRAGMA_DISABLE_DEPRECATION_WARNINGS
		static FWmfAudioEncoderFactory WmfAudioEncoderFactory;
		FAudioEncoderFactory::RegisterFactory(WmfAudioEncoderFactory);
		PRAGMA_ENABLE_DEPRECATION_WARNINGS
#endif


		// Log all available encoders
		{
			auto CodecsInfo = [&](auto&& Factories) -> FString
			{
				FString Str;
				for (auto&& Factory : Factories)
				{
					PRAGMA_DISABLE_DEPRECATION_WARNINGS
					Str += FString::Printf(TEXT(", %s(%s) "), Factory->GetName(), *FString::Join(Factory->GetSupportedCodecs(), TEXT("/")));
					PRAGMA_ENABLE_DEPRECATION_WARNINGS
				}
				
				if (Str.IsEmpty())
				{
					return FString("None");
				}
				else
				{
					return Str;
				}
			};

			PRAGMA_DISABLE_DEPRECATION_WARNINGS
			UE_LOGF(LogAVEncoder, Log, "Available audio encoders: %ls ", *CodecsInfo(FAudioEncoderFactory::GetAllFactories()));
			PRAGMA_ENABLE_DEPRECATION_WARNINGS
		}
		
	}
}