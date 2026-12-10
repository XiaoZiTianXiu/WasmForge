// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/Interface.h"
#if WITH_EDITORONLY_DATA
#include "Animation/MeshDeformerGeometryReadback.h"
#endif // WWITH_EDITORONLY_DATA
#include "IOptimusDeformerGeometryReadbackProvider.generated.h"


UINTERFACE(MinimalAPI)
class UOptimusDeformerGeometryReadbackProvider :
	public UInterface
{
	GENERATED_BODY()
};


class IOptimusDeformerGeometryReadbackProvider
{
	GENERATED_BODY()

public:
#if WITH_EDITORONLY_DATA
	virtual bool RequestReadbackDeformerGeometry(TUniquePtr<FMeshDeformerGeometryReadbackRequest> InRequest) = 0;
#endif // WWITH_EDITORONLY_DATA
};
