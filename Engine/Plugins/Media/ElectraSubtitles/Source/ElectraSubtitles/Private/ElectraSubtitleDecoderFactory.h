// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/SharedPointer.h"

class IElectraSubtitleDecoder;

class IElectraSubtitleDecoderFactory
{
public:
	virtual ~IElectraSubtitleDecoderFactory() = default;
	virtual TSharedPtr<IElectraSubtitleDecoder, ESPMode::ThreadSafe> CreateDecoder(const FString& SubtitleCodecName) = 0;
};


class IElectraSubtitleDecoderFactoryRegistry
{
public:
	virtual ~IElectraSubtitleDecoderFactoryRegistry() = default;

	struct FCodecInfo
	{
		FString	CodecName;
		int32 Priority = 0;
	};

	virtual void AddDecoderFactory(const TArray<FCodecInfo>& InCodecInformation, IElectraSubtitleDecoderFactory* InDecoderFactory) = 0;

};

