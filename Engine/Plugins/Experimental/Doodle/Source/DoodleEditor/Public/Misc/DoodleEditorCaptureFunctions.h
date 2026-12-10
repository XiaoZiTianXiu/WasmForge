// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "HAL/Platform.h"
#include "Misc/OptionalFwd.h"
#include "Templates/FunctionFwd.h"

#define UE_API DOODLEEDITOR_API

struct FImageView;

namespace UE::Doodle
{

class IEditorContext;
class SEditorOverlay;
class UDoodleEditorToolboxContext;
class UDoodleSceneObject;

struct FCaptureSceneOptions
{
	/**
	 * Whether to include the capture context, when the overlay has one, with the active mode's content composited on top.
	 * An overlay with no context always captures the mode content on its own.
	 */
	bool bIncludeContext = true;
};

/** Returns true if, for the given context, CaptureScene with the same options has something to capture */
UE_API bool CanCaptureScene(const UDoodleEditorToolboxContext* InContext, FCaptureSceneOptions InOptions = FCaptureSceneOptions());

/** Returns true if, for the given overlay, CaptureScene with the same options has something to capture */
UE_API bool CanCaptureScene(const SEditorOverlay* InOverlay, FCaptureSceneOptions InOptions = FCaptureSceneOptions());

/** Always false: there is nothing to capture without an overlay or toolbox context */
UE_API bool CanCaptureScene(TYPE_OF_NULLPTR, FCaptureSceneOptions InOptions = FCaptureSceneOptions());

/** Captures the overlay of the given toolbox context. See the overlay version of CaptureScene. */
UE_API bool CaptureScene(const UDoodleEditorToolboxContext* InContext, TFunctionRef<bool(FImageView)> InFunc, FCaptureSceneOptions InOptions);

/** Always false: there is nothing to capture without an overlay or toolbox context */
UE_API bool CaptureScene(TYPE_OF_NULLPTR, TFunctionRef<bool(FImageView)> InFunc, FCaptureSceneOptions InOptions);

/**
 * Captures the given overlay and if it succeeds, calls the given functor to process the image view of the scene.
 * Captures the pixels the overlay context puts under the drawings (e.g. its viewport), with the active mode's content widget on top, if the mode has one.
 * Without such pixels, captures the mode content widget on its own.
 * NOTE: A short-lived non-owning image view is passed through the functor and is only valid in the scope of the functor.
 * For cases that need to persist the data, copy the FImageView into a data struct that owns the memory allocation (e.g. FImage)
 * @return true if the functor was called and the functor returned true.
 */
UE_API bool CaptureScene(const SEditorOverlay* InOverlay, TFunctionRef<bool(FImageView)> InFunc, FCaptureSceneOptions InOptions);

/**
 * Captures the drawings of the given scene object at the context's capture size, mapped by the context's view box and size mode, and if it succeeds, calls the given functor to process the image view of the scene.
 * Captures the pixels the context puts under the drawings, with the drawings on top, unless the options leave the context out.
 * The image view passed to the functor is only valid in the scope of the functor.
 * @return true if the functor was called and the functor returned true. False if the scene object is null or the context has no capture size.
 */
UE_API bool CaptureScene(const IEditorContext& InContext, const UDoodleSceneObject* InSceneObject, TFunctionRef<bool(FImageView)> InFunc, FCaptureSceneOptions InOptions);

/** Exports the scene image to a PNG. Returns true if operation succeeded. */
UE_API bool SaveImageAsPNG(FImageView InImageView, FString InFilepath, TOptional<FString> InFilename);

/** Exports the scene image as a Texture. Returns true if operation succeeded. */
UE_API bool SaveImageAsTexture(FImageView InImageView, FString InAssetPath, TOptional<FString> InAssetName);

} // UE::Doodle

#undef UE_API
