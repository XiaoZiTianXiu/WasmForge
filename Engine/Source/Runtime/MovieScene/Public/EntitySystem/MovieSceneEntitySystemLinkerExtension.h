// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"

namespace UE
{
namespace MovieScene
{

/** Base extension identifier for a UMovieSceneEntitySystemLinker */
struct FEntitySystemLinkerExtensionID
{
	int32 ID;
};

/** Typed extension identifier for a UMovieSceneEntitySystemLinker */
template<typename ExtensionType>
struct TEntitySystemLinkerExtensionID : FEntitySystemLinkerExtensionID
{
	explicit TEntitySystemLinkerExtensionID(int32 InID)
		: FEntitySystemLinkerExtensionID{ InID }
	{}
};


} // namespace MovieScene
} // namespace UE
