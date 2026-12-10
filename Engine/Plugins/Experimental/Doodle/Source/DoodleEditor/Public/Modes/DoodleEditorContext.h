// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Concepts/StaticClassProvider.h"
#include "Containers/ArrayView.h"
#include "DoodleView.h"
#include "HAL/Platform.h"
#include "Math/MathFwd.h"
#include "Misc/Optional.h"
#include "Templates/Casts.h"
#include "Templates/FunctionFwd.h"
#include "Templates/Models.h"

class FString;
class UClass;
class UObject;
struct FImageView;

namespace UE::Doodle
{

struct FPixelMask;

/** An object the host shows in pixels under the drawings */
struct FEditorContextCoveredObject
{
	/** The object, for example an actor */
	UObject* Object = nullptr;

	/** The part of the object that is shown, for example one of the actor's components, or null */
	UObject* Subobject = nullptr;

	/** Number of the mask's pixels the object is shown in */
	int32 PixelCount = 0;

	/** Number of pixels of the whole capture the object is shown in */
	int32 TotalPixelCount = 0;
};

/** Holds context information for the editor overlay to use */
class IEditorContext
{
public:
	virtual ~IEditorContext() = default;

	/** The object the overlay's drawings are scoped by. Typically, a UWorld. */
	virtual UObject* GetProviderScope() const = 0;

	template<typename T> requires TModels_V<CStaticClassProvider, T>
	T* FindContextObject() const
	{
		return ::Cast<T>(this->FindContextObject(T::StaticClass()));
	}

	/** The first object of the given class this host exposes, or null if it has none */
	UObject* FindContextObject(UClass* InContextObjectClass) const
	{
		return this->OnFindContextObject(InContextObjectClass);
	}

	/** How drawings are sized to the overlay. Queried every frame. */
	virtual ESizeMode GetSizeMode() const = 0;

	/** View box the drawings are mapped from, or unset for the canvas default. Queried every frame. */
	virtual TOptional<FViewBox> GetViewBox() const
	{
		return {};
	}

	/** Returns the rect of the overlay that the drawings are placed in. Return unset to use the whole overlay. This is called every frame. */
	virtual TOptional<FViewRect> GetViewRect() const
	{
		return {};
	}

	/** Returns whether the overlay should let the mouse wheel and the right and middle mouse buttons pass through, to be handled by other widgets */
	virtual bool ShouldPassNavigationInput() const
	{
		return false;
	}

	/** Size of the pixels a capture puts under the drawings (e.g. the viewport). Unset if the host has none, zero if it cannot read them now. */
	virtual TOptional<FIntPoint> GetCaptureSize() const = 0;

	/** Calls the given function with a view of the pixels a capture puts under the drawings, sized as GetCaptureSize, with straight alpha. False if they cannot be read. */
	virtual bool CaptureImage(TFunctionRef<void(FImageView)> InFunc) const = 0;

	/**
	 * Calls the given function once for each mask and each object the host shows in the mask's pixels, with the index of the mask.
	 * The masks are in the pixels of a capture, sized as GetCaptureSize. Only the object in front at each pixel counts.
	 * Returns false if the host can't tell what it shows under the drawings.
	 */
	virtual bool VisitCoveredObjects(TConstArrayView<FPixelMask> InMasks, TFunctionRef<void(int32, const FEditorContextCoveredObject&)> InFunc) const
	{
		return false;
	}

	/** Non-localized description of where the overlay is hosted (e.g. SLevelViewport). Not meant for display. */
	virtual FString GetDescription() const = 0;

protected:
	virtual UObject* OnFindContextObject(UClass* InContextObjectClass) const = 0;
};

} // UE::Doodle
