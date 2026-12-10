// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Modes/DoodleEditorMode.h"
#include "Templates/SharedPointer.h"
#include "UObject/NameTypes.h"
#include "Widgets/SUserWidget.h"

#define UE_API DOODLEEDITOR_API

class UClass;
class UObject;

namespace UE::Doodle
{

class IEditorContext;

/** Overlay widget hosting the toolbox over the content of the active mode */
class SEditorOverlay : public SUserWidget
{
public:
	using Super = SUserWidget;

	SLATE_BEGIN_ARGS(SEditorOverlay) {}
		SLATE_ARGUMENT(TSharedPtr<IEditorContext>, Context)
		SLATE_EVENT(TDelegate<void(TSharedRef<SEditorOverlay>)>, OnRequestExit)
	SLATE_END_ARGS()

	[[nodiscard]] static UE_API TSharedRef<SEditorOverlay> New();

	virtual void Construct(const FArguments& InArgs) = 0;

	/** Returns the host of the overlay */
	virtual TSharedRef<IEditorContext> GetOverlayContext() const = 0;

	/** Find the first context object for the overlay of the given class */
	virtual UObject* FindContextObject(UClass* InContextObjectClass) const = 0;

	/** Returns the mode currently hosted by the overlay */
	virtual TSharedPtr<FMode> GetActiveMode() const = 0;

	/** Activates the mode with the given mode name, creating it if needed. Null if the mode is not supported. */
	virtual TSharedPtr<FMode> ActivateMode(FName InModeName) = 0;

	/** Activates the supported mode after the active one, in display order. After the last mode, goes back to the first. */
	virtual void CycleMode() = 0;

	/** Returns the active mode if it is of the given type */
	template<CMode T>
	TSharedPtr<T> CastActiveMode() const
	{
		return CastMode<T>(this->GetActiveMode());
	}

	/** Returns the active mode if it has the given mode name */
	virtual TSharedPtr<FMode> CastActiveMode(FName InModeName) const = 0;

	/** Returns the mode of the given type if the overlay has created it */
	template<CMode T>
	TSharedPtr<T> FindMode() const
	{
		return ::StaticCastSharedPtr<T>(this->FindMode(TModeTraits<T>::GetModeName()));
	}

	/** Returns the mode with the given mode name if the overlay has created it */
	virtual TSharedPtr<FMode> FindMode(FName InModeName) const = 0;

	/** Returns the mode of the given type, creating it without activating it if needed. Null if the mode is not supported. */
	template<CMode T>
	TSharedPtr<T> FindOrCreateMode()
	{
		return ::StaticCastSharedPtr<T>(this->FindOrCreateMode(TModeTraits<T>::GetModeName()));
	}

	/** Returns the mode with the given mode name, creating it without activating it if needed. Null if the mode is not supported. */
	virtual TSharedPtr<FMode> FindOrCreateMode(FName InModeName) = 0;

	/** Gives the overlay keyboard focus on the next tick, unless another widget has it by then */
	virtual void RequestKeyboardFocus() = 0;
};

} // UE::Doodle

#undef UE_API
