// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

class UObject;
class ULevelSequence;
class UMediaStream;

class FMediaStreamEditorSequencerLibrary
{
public:
	static ULevelSequence* GetLevelSequence();
	
	static bool HasTrack(UMediaStream* InMediaStream);

	static bool CanAddTrack(UMediaStream* InMediaStream);

	static bool AddTrack(UMediaStream* InMediaStream);
};
