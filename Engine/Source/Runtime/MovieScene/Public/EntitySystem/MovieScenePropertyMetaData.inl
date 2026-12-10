// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "EntitySystem/MovieScenePropertyMetaData.h"
#include "EntitySystem/MovieScenePropertyRegistry.h"
#include "EntitySystem/MovieSceneComponentRegistry.h"

namespace UE
{
namespace MovieScene
{


template<typename ...MetaDataTypes>
void TPropertyMetaDataComponents<TPropertyMetaData<MetaDataTypes...>>::Initialize(FComponentRegistry* ComponentRegistry, MakeTCHARPtr<MetaDataTypes>... DebugNames)
{
	Initialize(ComponentRegistry->NewComponentType<MetaDataTypes...>(DebugNames, EComponentTypeFlags::CopyToOutput)...);
}


} // namespace MovieScene
} // namespace UE


