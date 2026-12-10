// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

// Datasmith facade.
#include "DatasmithFacadeElement.h"


class DATASMITHFACADE_API FDatasmithFacadeMaterialID : 
	public FDatasmithFacadeElement
{
public:
	FDatasmithFacadeMaterialID(
		const TCHAR* MaterialIDName
	);

	virtual ~FDatasmithFacadeMaterialID() {}

	void SetId(
		int32 Id
	);
	
	int32 GetId() const;

#ifdef SWIG_FACADE
protected:
#endif

	FDatasmithFacadeMaterialID(
		const TSharedRef<IDatasmithMaterialIDElement>& InMaterialElement
	);

	TSharedRef<IDatasmithMaterialIDElement> GetMaterialIDElement() const;
};