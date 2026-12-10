// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

class SDockTab;
class FTabManager;
class SWindow;

namespace UE::Slate::Private
{
	/**
	 * Creates a new floating SWindow containing a docking area with a single tab stack,
	 * opens InTab inside it, and registers the window with Slate.
	 *
	 * Parenting follows tab role conventions:
	 *   MajorTab / NomadTab  ->  nested under the global root window (top-level if none)
	 *   Other roles          ->  nested under InParentWindow (top-level if none)
	 *
	 * @return The newly created and registered window.
	 */
	TSharedRef<SWindow> CreateFloatingWindowForTab(
		const TSharedRef<SDockTab>& InTab,
		const TSharedRef<FTabManager>& InTabManager,
		const TSharedPtr<SWindow>& InParentWindow,
		const FVector2D& InScreenPosition,
		const FVector2D& InClientSize
	);

} // namespace UE::Slate::Private
