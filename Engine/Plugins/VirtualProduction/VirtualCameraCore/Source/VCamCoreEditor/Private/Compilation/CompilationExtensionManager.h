// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/SharedPointer.h"

class UModifierCompilationBlueprintExtension;

namespace UE::VCamCoreEditor
{
	/** Manages all of the plugin's UBlueprintExtensions making sure they are added when a Blueprint asset is loaded. */
	class FCompilationExtensionManager : public TSharedFromThis<FCompilationExtensionManager>
	{
	public:

		~FCompilationExtensionManager();

		void Init();

	private:

		void OnAssetLoaded(UObject* Object) const;
	};
}


