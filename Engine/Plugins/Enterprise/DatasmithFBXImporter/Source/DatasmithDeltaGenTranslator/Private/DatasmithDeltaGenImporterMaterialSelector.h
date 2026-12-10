// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "ReferenceMaterials/DatasmithReferenceMaterial.h"
#include "ReferenceMaterials/DatasmithReferenceMaterialSelector.h"


enum class EDatasmithReferenceMaterialType : uint8;

class IDatasmithMaterialInstanceElement;

class FDatasmithDeltaGenImporterMaterialSelector : public FDatasmithReferenceMaterialSelector
{
public:
	FDatasmithDeltaGenImporterMaterialSelector();

	virtual bool IsValid() const override;
	virtual const FDatasmithReferenceMaterial& GetReferenceMaterial( const TSharedPtr< IDatasmithMaterialInstanceElement >& InDatasmithMaterial ) const override;

protected:
	bool IsValidMaterialType( EDatasmithReferenceMaterialType InType ) const;

private:
	FDatasmithReferenceMaterial ReferenceMaterial;
	FDatasmithReferenceMaterial ReferenceMaterialTransparent;
};
