// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Styling/SlateStyle.h"

namespace UE::Chaos::ClothAsset
{
	/**
	 * Editor style setting up the cloth asset icons in editor.
	 * TODO: Merge all styles to a single singleton.
	 */
	class FClothComponentEditorStyle final : public FSlateStyleSet
	{
	public:
		FClothComponentEditorStyle();
		virtual ~FClothComponentEditorStyle() override;

	public:
		static FClothComponentEditorStyle& Get()
		{
			if (!Singleton.IsSet())
			{
				Singleton.Emplace();
			}
			return Singleton.GetValue();
		}

		static void Destroy()
		{
			Singleton.Reset();
		}

	private:
		static TOptional<FClothComponentEditorStyle> Singleton;
	};
}  // End namespace UE::Chaos::ClothAsset
