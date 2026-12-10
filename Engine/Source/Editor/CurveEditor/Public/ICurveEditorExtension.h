// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once
#include "Templates/SharedPointer.h"

class FUICommandList;
class FExtender;

class ICurveEditorExtension
{
public:
	virtual ~ICurveEditorExtension() = default;

	/**
	 * Allows the editors to bind commands.
	 *
	 * @param CommandBindings The existing command bindings to map to.
	*/
	virtual void BindCommands(TSharedRef<FUICommandList> CommandBindings) = 0;

	/**
	 * Allows the editors to extend the toolbar.
	 *
	 * @param InCommandList The existing command bindings to map to.
	 */
	virtual TSharedPtr<FExtender> MakeToolbarExtender(const TSharedRef<FUICommandList>& InCommandList) { return nullptr; }
};
