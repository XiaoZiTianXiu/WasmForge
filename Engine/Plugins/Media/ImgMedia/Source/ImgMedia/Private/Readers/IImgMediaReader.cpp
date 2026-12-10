// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Readers/IImgMediaReader.h"

#include "Player/ImgMediaTextureSample.h"

TSharedPtr<FImgMediaTextureSample, ESPMode::ThreadSafe> IImgMediaReader::CreateSample()
{
	return MakeShared<FImgMediaTextureSample, ESPMode::ThreadSafe>();
}
