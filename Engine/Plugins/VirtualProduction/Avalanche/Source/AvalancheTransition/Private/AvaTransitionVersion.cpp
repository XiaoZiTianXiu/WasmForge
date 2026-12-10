// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AvaTransitionVersion.h"
#include "Serialization/CustomVersion.h"

namespace UE::AvaTransition
{
	const FGuid FBehaviorVersion::Guid(0x57DE9A66, 0x3FB04693, 0x8ED244A4, 0x2FD1D9BD);
	FCustomVersionRegistration GRegisterBehaviorVersion(FBehaviorVersion::Guid, FBehaviorVersion::LatestVersion, TEXT("AvaTransitionBehaviorVersion"));

} // UE::AvaTransition
