// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

class UClass;
class UEngineCustomTimeStep;

namespace UE::TakeRecorder
{
/** Shows a notification that the user has not set up any timecode provider. */
void ShowNoTimecodeProviderNotification();

/** Shows a notification that the configured time step class could not be resolved. */
void ShowNoTimeStepClassNotification();
}
