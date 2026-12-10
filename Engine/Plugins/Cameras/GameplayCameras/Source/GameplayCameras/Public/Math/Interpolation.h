// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

namespace UE::Cameras
{

/**
 * Smoothstep interpolation
 * 
 * @param Value  A value between 0 and 1
 */
inline float SmoothStep(float Value)
{
	return (Value * Value * (3.f - 2.f * Value));
}

/**
 * Smootherstep interpolation
 *
 * @param Value  A value between 0 and 1
 */
inline float SmootherStep(float Value)
{
	return (Value * Value * Value * (Value * (Value * 6.f - 15.f) + 10.f));
}

}  // namespace UE::Cameras

