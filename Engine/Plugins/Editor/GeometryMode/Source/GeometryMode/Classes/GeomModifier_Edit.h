// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.


/**
 *
 */


//~=============================================================================
// GeomModifier_Edit: Maniupalating selected objects with the widget
//~=============================================================================

#pragma once

#include "GeomModifier.h"
#include "GeomModifier_Edit.generated.h"

class FViewport;

UCLASS(autoexpandcategories=Settings)
class UGeomModifier_Edit : public UGeomModifier
{
	GENERATED_UCLASS_BODY()

	virtual bool SupportsCurrentSelection() override;

	//~ Begin UGeomModifier Interface
	virtual bool InputDelta(class FEditorViewportClient* InViewportClient,FViewport* InViewport,FVector& InDrag,FRotator& InRot,FVector& InScale) override;	
	//~ End UGeomModifier Interface
};
