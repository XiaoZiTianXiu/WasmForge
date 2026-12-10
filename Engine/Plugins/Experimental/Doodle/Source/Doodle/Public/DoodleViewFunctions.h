// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/ContainersFwd.h"
#include "Math/MathFwd.h"

#define UE_API DOODLE_API

namespace UE::Doodle
{

struct FDoodleErasers;
struct FDoodleScene;
struct FViewTransform;

/**
 * Transforms the source scene in view box space into the target scene in viewport space according to the given view transform.
 * The target must be a copy of the source's geometry. In other words, the geometry change ids must match (i.e. have the same structure).
 * In parallel, the points of the scene are split over several threads.
 */
UE_API void ViewTransformScene(FDoodleScene& OutTarget, const FDoodleScene& InSource, const FViewTransform& InViewTransform, bool bInParallel = true);

/**
 * Transforms only the scene transforms of the source scene in view box space into the target scene in viewport space.
 * For a target already view transformed from the source, when nothing but the scene transforms changed since.
 * The target must be a copy of the source's geometry. In other words, the geometry change ids must match (i.e. have the same structure).
 */
UE_API void ViewTransformSceneTransforms(FDoodleScene& OutTarget, const FDoodleScene& InSource, const FViewTransform& InViewTransform);

/** Replaces the target erasers with the source erasers, transformed from view box space into viewport space according to the given view transform */
UE_API void ViewTransformErasers(FDoodleErasers& OutTarget, const FDoodleErasers& InSource, const FViewTransform& InViewTransform);

/**
 * Transforms the source scene in viewport space into the target scene in view box space according to the given view transform.
 * The target must be a copy of the source's geometry. In other words, the geometry change ids must match (i.e. have the same structure).
 * In parallel, the points of the scene are split over several threads.
 */
UE_API void ViewInverseTransformScene(FDoodleScene& OutTarget, const FDoodleScene& InSource, const FViewTransform& InViewTransform, bool bInParallel = true);

} // UE::Doodle

#undef UE_API
