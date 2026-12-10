// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "CoreMinimal.h"
#include "HAL/Platform.h"
#include "Templates/UniquePtr.h"

namespace AVEncoder
{
	class FAudioEncoder;

	class UE_DEPRECATED(5.4, "AVEncoder has been deprecated. Please use the AVCodecs plugin family instead.") FAudioEncoderFactory
	{
	public:
		PRAGMA_DISABLE_DEPRECATION_WARNINGS
		virtual ~FAudioEncoderFactory() {}
		PRAGMA_ENABLE_DEPRECATION_WARNINGS
		virtual const TCHAR* GetName() const = 0;
		virtual TArray<FString> GetSupportedCodecs() const = 0;
		PRAGMA_DISABLE_DEPRECATION_WARNINGS
		virtual TUniquePtr<FAudioEncoder> CreateEncoder(const FString& Codec) = 0;
		PRAGMA_ENABLE_DEPRECATION_WARNINGS

		static AVENCODER_API void RegisterFactory(FAudioEncoderFactory& Factory);
		static AVENCODER_API void UnregisterFactory(FAudioEncoderFactory& Factory);
		static AVENCODER_API FAudioEncoderFactory* FindFactory(const FString& Codec);
		static AVENCODER_API const TArray<FAudioEncoderFactory*> GetAllFactories();

	private:
		static AVENCODER_API TArray<FAudioEncoderFactory*> Factories;
	};
}
