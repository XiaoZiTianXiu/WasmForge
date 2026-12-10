// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Concepts/ConvertibleTo.h"
#include "Concepts/DerivedFrom.h"
#include "Input/Reply.h"
#include "Internationalization/Text.h"
#include "Misc/Optional.h"
#include "Templates/SharedPointer.h"
#include "Textures/SlateIcon.h"
#include "UObject/NameTypes.h"

#define UE_API DOODLEEDITOR_API

class FUICommandList;
class SWidget;
class UToolMenu;

namespace UE::Doodle
{

class IEditorContext;

/** A set of content and tools the editor overlay hosts under its toolbox */
class FMode
{
public:
	UE_API FMode();

	virtual ~FMode() = default;

	/** Initializes the mode with its TModeTraits name. Called once. */
	void Initialize(FName InModeName, TSharedRef<IEditorContext> InContext);

	/** Name cached on Initialize. Used to find a mode by type. */
	UE_API FName GetModeName() const;

	/** Commands the mode binds while active */
	UE_API TSharedRef<FUICommandList> GetCommandList() const;

	/** Called when the overlay makes this the active mode */
	void Enter();

	/** Called when the overlay switches away from this mode, or is destroyed while this is the active mode */
	void Exit();

	/** Gets the mode content widget, or SNullWidget::NullWidget if it has none */
	TSharedRef<SWidget> GetWidget() const;

	/** Adds the mode's sections to the toolbox */
	void PopulateToolbox(UToolMenu* InToolMenu) const;

	/** Gets the row the toolbox shows above its buttons, inside its border, or null if the mode has none */
	TSharedPtr<SWidget> GetToolboxHeader() const;

	/** Default reply to use for input the content did not handle */
	FReply GetDefaultReply() const;

	/** Called before a capture. For modes to hide elements that should not be drawn in the capture. */
	void BeginCapture();

	/** Called after a capture. Restores what OnBeginCapture hid */
	void EndCapture();

protected:
	virtual void OnInitialize(TSharedRef<IEditorContext> InContext)
	{
	}

	virtual void OnEnter()
	{
	}

	virtual void OnExit()
	{
	}

	virtual TSharedPtr<SWidget> OnGetWidget() const
	{
		return nullptr;
	}

	virtual void OnPopulateToolbox(UToolMenu* InToolMenu) const
	{
	}

	virtual TSharedPtr<SWidget> OnGetToolboxHeader() const
	{
		return nullptr;
	}

	virtual TOptional<FReply> OnGetDefaultReply() const
	{
		return {};
	}

	/** Called before a capture. For modes to hide elements that should not be drawn in the capture. */
	virtual void OnBeginCapture()
	{
	}

	/** Called after a capture. Restores what OnBeginCapture hid */
	virtual void OnEndCapture()
	{
	}

private:
	/** Unique name of the mode */
	FName ModeName;

	/** Commands the mode binds while active */
	TSharedRef<FUICommandList> CommandList;
};

/** Metadata used to present a mode in the toolbox */
struct FModeMetadata
{
	FText DisplayName;
	FText ToolTip;
	FSlateIcon Icon;
	int32 DisplayPriority = 0;
};

template<typename T>
struct TModeTraits;

template<typename T>
struct TModeTraitsBase
{
	/** Metadata used to present the mode in the toolbox */
	static FModeMetadata GetMetadata()
	{
		return { .DisplayName = FText::FromName(TModeTraits<T>::GetModeName()) };
	}

	/** Whether the mode can be used in the given context */
	static bool Supports(const IEditorContext& InContext)
	{
		return true;
	}
};

/**
 * Traits of a mode type. Specializations derive from TModeTraitsBase<T>, which defaults the optional members.
 *
 * Required:
 * static FName GetModeName(): unique name of the mode
 *
 * Optional:
 * static FModeMetadata GetMetadata(): how the mode is presented in the toolbox. Defaults to its name as display name.
 * static bool Supports(const IEditorContext&): whether the mode can be used in the given context
 */
template<typename T>
struct TModeTraits : TModeTraitsBase<T>
{
};

template<typename T>
concept CMode = UE::CDerivedFrom<T, FMode> && requires(const IEditorContext& InContext)
{
	{ TModeTraits<T>::GetModeName() } -> UE::CConvertibleTo<FName>;
	{ TModeTraits<T>::GetMetadata() } -> UE::CConvertibleTo<FModeMetadata>;
	{ TModeTraits<T>::Supports(InContext) } -> UE::CConvertibleTo<bool>;
};

/** Returns the mode if it is of the given type, matched by its mode name */
template<CMode T>
TSharedPtr<T> CastMode(const TSharedPtr<FMode>& InMode)
{
	if (InMode.IsValid() && InMode->GetModeName() == TModeTraits<T>::GetModeName())
	{
		return ::StaticCastSharedPtr<T>(InMode);
	}
	return nullptr;
}

} // UE::Doodle

#undef UE_API
