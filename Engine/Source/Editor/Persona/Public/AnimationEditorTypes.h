// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

//////////////////////////////////////////////////////////////////////////
// ELocalAxesMode

namespace ELocalAxesMode
{
enum Type
{
	None,
	Selected,
	All,
	NumAxesModes
};
}; // namespace ELocalAxesMode

//////////////////////////////////////////////////////////////////////////
// ELocalAxesMode

namespace EDisplayInfoMode
{
enum Type
{
	None,
	Basic,
	Detailed,
	SkeletalControls,
	NumInfoModes
};
}; // namespace EDisplayInfoMode

namespace EAnimationPlaybackSpeeds
{
enum Type
{
	OneTenth = 0,
	Quarter,
	Half,
	ThreeQuarters,
	Normal,
	Double,
	FiveTimes,
	TenTimes,
	Custom,
	NumPlaybackSpeeds
};

extern float Values[NumPlaybackSpeeds];
}; // namespace EAnimationPlaybackSpeeds
