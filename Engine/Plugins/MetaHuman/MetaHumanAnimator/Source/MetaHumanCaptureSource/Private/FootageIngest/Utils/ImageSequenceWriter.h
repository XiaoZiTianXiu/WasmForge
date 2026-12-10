// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

class IMediaTextureSample;

class IImageSequenceWriter
{
public:
	virtual bool Open(const FString& InDirPath) = 0;
	virtual bool Append(IMediaTextureSample* InDirPath) = 0;
	virtual void Close() = 0;
	virtual ~IImageSequenceWriter() = default;

	static TSharedPtr<IImageSequenceWriter, ESPMode::ThreadSafe> Create();
};
