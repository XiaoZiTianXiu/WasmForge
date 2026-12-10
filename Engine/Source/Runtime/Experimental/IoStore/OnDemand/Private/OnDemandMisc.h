// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/StringFwd.h"
#include "Containers/UnrealString.h"

class FIoChunkId;

#define UE_API IOSTOREONDEMAND_API

namespace UE::IoStore
{

UE_API FStringView TryConvertChunkIdToPackageName(
	const FIoChunkId& ChunkId,
	FUtf8StringBuilderBase& OutFilename,
	FStringBuilderBase& OutPackageName,
	FStringBuilderBase* OutError = nullptr);

UE_API FString TryConvertChunkIdToPackageName(
	const FIoChunkId& ChunkId,
	FString& OutFilename,
	FStringBuilderBase* OutError = nullptr);

} // namespace UE::IoStore

#undef UE_API 
