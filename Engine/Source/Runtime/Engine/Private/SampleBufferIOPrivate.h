// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"

namespace Audio::SampleBufferIOPrivate
{
	// Package name for a Sound Wave written by FSoundWavePCMWriter.
	// A long package path under a mounted root, such as "/Game/Audio" or "/MyPlugin/Audio", is used as given.
	// Any other path, including one like "/Audio" whose first folder isn't a mount point, is relative to the project's Content folder.
	FString MakeSoundWavePackageName(FString InPath, const FString& InFileName);
}
