// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DatasmithSketchupMaterialSelector.h"

#include "Materials/MaterialInstanceConstant.h"
#include "Misc/PackageName.h"

namespace UE
{
	namespace DatasmithInterchange
	{
		namespace SketchUp
		{
			const TCHAR* MaterialPath = TEXT("/DatasmithContent/Materials/SketchupReference.SketchupReference");
		}

		FDatasmithSketchUpMaterialSelector::FDatasmithSketchUpMaterialSelector()
		{
			bIsValid = FPackageName::DoesPackageExist(SketchUp::MaterialPath);
		}

		const TCHAR* FDatasmithSketchUpMaterialSelector::GetMaterialPath(EDatasmithReferenceMaterialType MaterialType) const
		{
			return SketchUp::MaterialPath;
		}

#if WITH_EDITOR
		void FDatasmithSketchUpMaterialSelector::PostImportProcess(EDatasmithReferenceMaterialType MaterialType, EDatasmithReferenceMaterialQuality, UMaterialInstanceConstant* MaterialInstance) const
		{
			if (MaterialInstance)
			{
				if (MaterialType == EDatasmithReferenceMaterialType::Transparent)
				{
					MaterialInstance->BasePropertyOverrides.bOverride_BlendMode = true;
					MaterialInstance->BasePropertyOverrides.BlendMode = BLEND_Translucent;
				}
			}

		}
#endif
	}
}