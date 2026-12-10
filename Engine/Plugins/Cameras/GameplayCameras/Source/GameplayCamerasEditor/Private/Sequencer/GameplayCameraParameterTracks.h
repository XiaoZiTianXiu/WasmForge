// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Misc/EngineVersionComparison.h"
#include "Misc/Guid.h"
#include "PropertyPath.h"
#include "Templates/SharedPointer.h"

class FProperty;
class ISequencer;
class UGameplayCameraComponentBase;

#if UE_VERSION_NEWER_THAN_OR_EQUAL(5,6,0)

namespace UE::Cameras::Internal
{

/** Index of the property naming the parameter in a camera parameter path, after the component's reference and its parameters. */
#if UE_VERSION_NEWER_THAN_OR_EQUAL(5,7,0)
constexpr int32 CameraParameterPropertyIndex = 2;
#else
// Before 5.7.0 the path also goes through the property bag's "Value" struct.
constexpr int32 CameraParameterPropertyIndex = 3;
#endif

/** Collects the paths, from the component, of the camera parameters that Sequencer can key. */
void GetKeyablePropertyPaths(TSharedPtr<ISequencer> Sequencer, const UGameplayCameraComponentBase* CameraComponentBase, TArray<FPropertyPath>& KeyablePropertyPaths);

/** Whether Property is one of the camera parameter structs, whose tracks are named after the parameter. */
bool IsCameraParameterStruct(const FProperty* Property);

/**
 * Adds a track keying PropertyPath on the binding, as the binding's Camera Parameters menu does.
 * PropertyIndexForTrackName names the track after that property in the path, or INDEX_NONE keeps the default name.
 */
void AddCameraParameterTrack(TSharedRef<ISequencer> Sequencer, const FGuid& ObjectBinding, const FPropertyPath& PropertyPath, int32 PropertyIndexForTrackName);

}  // namespace UE::Cameras::Internal

#endif  // >=5.6.0
