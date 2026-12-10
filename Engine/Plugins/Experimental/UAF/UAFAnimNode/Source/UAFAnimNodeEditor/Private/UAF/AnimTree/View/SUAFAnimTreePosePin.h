// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "SGraphPin.h"

class UEdGraphPin;
struct FSlateBrush;

namespace UE::UAF::AnimNodeEditor
{
	/**
	 * A pose pin
	 */
	class SUAFAnimTreePosePin : public SGraphPin
	{
	public:
		SLATE_BEGIN_ARGS(SUAFAnimTreePosePin) {}
		SLATE_END_ARGS()

		void Construct(const FArguments& InArgs, UEdGraphPin* InPin);

	protected:
		// SGraphPin interface
		virtual const FSlateBrush* GetPinIcon() const override;

	private:
		// SGraphPin only caches the unhovered pair, so the hovered variants live here.
		const FSlateBrush* CachedImg_Pin_ConnectedHovered = nullptr;
		const FSlateBrush* CachedImg_Pin_DisconnectedHovered = nullptr;
	};
}
