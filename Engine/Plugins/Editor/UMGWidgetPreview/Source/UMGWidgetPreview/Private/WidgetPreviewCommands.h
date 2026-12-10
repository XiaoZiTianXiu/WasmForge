// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Framework/Commands/Commands.h"

namespace UE::UMGWidgetPreview::Private
{
	class FWidgetPreviewCommands
		: public TCommands<FWidgetPreviewCommands>
	{
	public:
		FWidgetPreviewCommands();

		//~ Begin TCommands
		virtual void RegisterCommands() override;
		//~ End TCommands

	public:
		TSharedPtr<FUICommandInfo> OpenEditor;

		/** Resets the state of the given preview. */
		TSharedPtr<FUICommandInfo> ResetPreview;
	};
}
