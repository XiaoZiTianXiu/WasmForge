// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "ReferenceMaterials/DatasmithReferenceMaterial.h"
#include "ReferenceMaterials/DatasmithReferenceMaterialSelector.h"


class IDatasmithMaterialInstanceElement;

class FDatasmithRuntimeMaterialSelector : public FDatasmithReferenceMaterialSelector
{
public:
	FDatasmithRuntimeMaterialSelector();
	virtual ~FDatasmithRuntimeMaterialSelector() = default;

	virtual bool IsValid() const override;
	virtual const FDatasmithReferenceMaterial& GetReferenceMaterial( const TSharedPtr< IDatasmithMaterialInstanceElement >& /*InDatasmithMaterial*/ ) const override;
	virtual void FinalizeMaterialInstance(const TSharedPtr< IDatasmithMaterialInstanceElement >& InDatasmithMaterial, UMaterialInstanceConstant* MaterialInstance) const override;

private:
	FDatasmithReferenceMaterial OpaqueMaterial;
	FDatasmithReferenceMaterial TransparentMaterial;
	FDatasmithReferenceMaterial CutoutMaterial;
};
