// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MaterialUndoCaptureParticipant.h"

#include "MaterialEditingLibrary.h"
#include "MaterialEditor/PreviewMaterial.h"
#include "MaterialGraph/MaterialGraph.h"
#include "Materials/Material.h"
#include "Materials/MaterialFunction.h"
#include "Materials/MaterialInstanceConstant.h"
#include "UObject/Package.h"

namespace UE::EditorToolset
{
	bool FMaterialUndoCaptureParticipant::IsDerivedEditorState(const UObject& Object) const
	{
		for (const UObject* Current = &Object; Current; Current = Current->GetOuter())
		{
			if (Current->IsA<UPreviewMaterial>() || Current->IsA<UMaterialGraph>())
			{
				return true;
			}
			if (Current->GetPackage() != GetTransientPackage())
			{
				continue;
			}
			const UMaterial* Material = Cast<UMaterial>(Current);
			if (Material && Material->MaterialGraph)
			{
				return true;
			}
			const UMaterialFunction* Function = Cast<UMaterialFunction>(Current);
			if (Function && Function->ParentFunction)
			{
				return true;
			}
		}
		return false;
	}

	void FMaterialUndoCaptureParticipant::PostRollback(TConstArrayView<UObject*> RestoredAssets)
	{
		// Rebuilt as the material tools do after an edit; otherwise an open editor keeps
		// showing, and would apply back, the edits that were just rolled back.
		for (UObject* Asset : RestoredAssets)
		{
			if (UMaterial* Material = Cast<UMaterial>(Asset))
			{
				UMaterialEditingLibrary::RefreshMaterialEditor(Material);
			}
			else if (UMaterialFunction* Function = Cast<UMaterialFunction>(Asset))
			{
				UMaterialEditingLibrary::RefreshMaterialFunctionEditor(Function);
			}
			else if (UMaterialInstanceConstant* Instance = Cast<UMaterialInstanceConstant>(Asset))
			{
				UMaterialEditingLibrary::RefreshMaterialInstanceEditor(Instance);
			}
		}
	}
}
