// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once


namespace UE
{
namespace MovieScene
{

template<typename InType, typename OutType>
void ConvertOperationalProperty(const InType& In, OutType& Out)
{
	Out = In;
}

} // namespace MovieScene
} // namespace UE


