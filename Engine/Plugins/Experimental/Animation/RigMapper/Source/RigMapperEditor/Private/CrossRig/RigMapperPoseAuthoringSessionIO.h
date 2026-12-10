// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"

struct FRigMapperPoseAuthoringSession;

/** Versioned authoring data only; never resolves assets or persists mapped preview poses. */
class FRigMapperPoseAuthoringSessionIO
{
public:
	/** On failure, OutJson is unchanged and OutError explains the rejected data. */
	static bool Serialize(const FRigMapperPoseAuthoringSession& InSession, FString& OutJson, FString& OutError);

	/** On failure, OutSession is unchanged. Missing pose values remain missing. */
	static bool Deserialize(const FString& InJson, FRigMapperPoseAuthoringSession& OutSession, FString& OutError);

	/** Explicit user-selected filename only. Writes a sibling temporary file before replacing the destination. */
	static bool Save(const FString& InFilename, const FRigMapperPoseAuthoringSession& InSession, FString& OutError);

	/** Reads authoring data without loading or modifying any referenced assets. */
	static bool Load(const FString& InFilename, FRigMapperPoseAuthoringSession& OutSession, FString& OutError);
};
