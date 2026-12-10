// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Modes/DoodleEditorMode.h"
#include "Templates/SharedPointer.h"
#include "UObject/Object.h"
#include "DoodleEditorToolboxContext.generated.h"

#define UE_API DOODLEEDITOR_API

class FUICommandList;

namespace UE::Doodle
{

class FEditorToolbox;
class SEditorOverlay;

UCLASS(MinimalAPI)
class UDoodleEditorToolboxContext : public UObject
{
	GENERATED_BODY()

public:
	void Initialize(TSharedRef<const FEditorToolbox> InToolbox, TSharedRef<FUICommandList> InCommandList);

	/** Returns the toolbox for this context */
	TSharedPtr<const FEditorToolbox> GetToolbox() const;

	/** Finds the context of the toolbox's overlay */
	UE_API UObject* FindOverlayContext(UClass* InContextClass) const;

	template<typename T> requires std::is_base_of_v<UObject, T>
	T* FindOverlayContext() const
	{
		return ::Cast<T>(this->FindOverlayContext(T::StaticClass()));
	}

	/** Describes where the toolbox's overlay is hosted, or empty if unknown. */
	FString GetOverlayContextDescription() const;

	/** Returns the active mode if it is of the given type */
	template<typename T> requires CMode<T>
	TSharedPtr<T> CastActiveMode() const
	{
		return CastMode<T>(this->GetActiveMode());
	}

	/** Returns the mode the toolbox's overlay is hosting */
	UE_API TSharedPtr<FMode> GetActiveMode() const;

	/** Gets the command list for this context. Internal use only. */
	TSharedPtr<FUICommandList> GetCommandList() const;

	/** Returns the overlay hosting the toolbox, or null. Internal use only. */
	TSharedPtr<SEditorOverlay> GetEditorOverlay() const;

private:
	/** Toolbox that created this context */
	TWeakPtr<const FEditorToolbox> ToolboxWeak;

	/** Command list for this context */
	TSharedPtr<FUICommandList> CommandList;
};

} // UE::Doodle

#undef UE_API
