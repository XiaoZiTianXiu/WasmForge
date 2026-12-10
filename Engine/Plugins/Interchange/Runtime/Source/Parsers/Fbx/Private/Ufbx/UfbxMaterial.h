// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

class UInterchangeBaseNodeContainer;

namespace UE::Interchange::Private
{
	class FUfbxParser;

	class FUfbxMaterial
	{
	public:
		explicit FUfbxMaterial(FUfbxParser& Parser)
			: Parser(Parser)
		{
		}

		void AddMaterials(UInterchangeBaseNodeContainer& NodeContainer);
		void AddAllTextures(UInterchangeBaseNodeContainer& NodeContainer);

	private:
		FUfbxParser& Parser;
	};
}
