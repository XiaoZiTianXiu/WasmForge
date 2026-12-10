// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IDetailCustomization.h"
#include "Templates/SharedPointer.h"

namespace UE::UAF::AnimNodeEditor
{
	/**
	 * Empties the details panel for an anim tree asset.
	 *
	 * The tree itself is edited through its graph, so the asset's own properties are noise that also costs real time to
	 * build. UAF.ShowAnimTreeAssetDetails brings back the compiled node for inspection.
	 */
	class FUAFAnimTreeDetails : public IDetailCustomization
	{
	public:
		static TSharedRef<IDetailCustomization> MakeInstance();

	private:
		// IDetailCustomization interface
		virtual void CustomizeDetails(IDetailLayoutBuilder& DetailBuilder) override;
	};
}
