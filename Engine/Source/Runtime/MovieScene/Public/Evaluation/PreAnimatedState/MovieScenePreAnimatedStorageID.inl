// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Evaluation/PreAnimatedState/MovieScenePreAnimatedStorageID.h"
#include "Evaluation/PreAnimatedState/MovieScenePreAnimatedStateExtension.h"

namespace UE
{
namespace MovieScene
{


template<typename StorageType>
TAutoRegisterPreAnimatedStorageID<StorageType>::TAutoRegisterPreAnimatedStorageID()
	: TPreAnimatedStorageID<StorageType>{ FPreAnimatedStateExtension::template RegisterStorage<StorageType>() }
{}


} // namespace MovieScene
} // namespace UE
