// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Decoder/ITmvMediaDecoderFactory.h"

class FApvMediaTmvDecoderFactory : public ITmvMediaDecoderFactory
{
public:
	virtual ~FApvMediaTmvDecoderFactory() = default;

	//~ Begin ITmvMediaDecoderFactory
	virtual const FString& GetName() const override;
	virtual TArray<FString> GetSupportedFileExtensions() const override;
	virtual int32 SupportsFormat(const FString& InCodecFormat, const TMap<FString, FVariant>& InOptions) const override;
	virtual void GetParserOptions(TMap<FString, FVariant>& OutOptions) const override;
	virtual TSharedPtr<ITmvMediaParser, ESPMode::ThreadSafe> CreateParser(const FString& InAccessUnitFormat, const TMap<FString, FVariant>& InOptions) override;
	virtual void GetDecoderOptions(TMap<FString, FVariant>& OutOptions) const override;
	virtual TSharedPtr<ITmvMediaDecoder, ESPMode::ThreadSafe> CreateDecoder(const FString& InCodecFormat, const TMap<FString, FVariant>& InOptions) override;
	//~ End ITmvMediaDecoderFactory
};