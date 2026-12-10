// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.


/**
 * Optimizes selected objects by attempting to merge their polygons back together.
 */

#pragma once

#include "GeomModifier_Triangulate.h"
#include "GeomModifier_Optimize.generated.h"

UCLASS()
class UGeomModifier_Optimize : public UGeomModifier_Triangulate
{
	GENERATED_UCLASS_BODY()


	//~ Begin UGeomModifier Interface
protected:
	virtual bool OnApply() override;
	//~ End UGeomModifier Interface
};
