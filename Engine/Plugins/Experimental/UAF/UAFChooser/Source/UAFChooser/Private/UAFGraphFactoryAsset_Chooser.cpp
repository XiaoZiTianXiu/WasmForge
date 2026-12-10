// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAFGraphFactoryAsset_Chooser.h"

#include "UAFAnimChooser.h"

void FUAFGraphFactoryAsset_Chooser::GetObjectReferences(TArray<const UObject*>& OutReferencedObjects) const
{ 
	OutReferencedObjects.Add(ChooserTable); 
}
