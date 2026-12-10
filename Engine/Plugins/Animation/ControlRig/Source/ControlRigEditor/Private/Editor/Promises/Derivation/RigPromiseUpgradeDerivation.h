// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"

class IControlRigEditorAssetInterface;

namespace UE::ControlRigEditor::Promises
{
	/** 
	 * Derives promises for assets that never their promises before. 
	 * Cannot be used for assets that already hold promises (ensured), it would overwrite existing data.
	 */
	class FRigPromiseUpgradeDerivation
	{
	public:
		UE_NONCOPYABLE(FRigPromiseUpgradeDerivation)

		explicit FRigPromiseUpgradeDerivation(IControlRigEditorAssetInterface& InAsset UE_LIFETIMEBOUND);

		void Compute();

	private:
		/** The asset to upgrade */
		IControlRigEditorAssetInterface& Asset;
	};
}
