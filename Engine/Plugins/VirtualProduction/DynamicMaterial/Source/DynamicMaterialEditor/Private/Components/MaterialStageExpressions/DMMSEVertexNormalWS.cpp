// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Components/MaterialStageExpressions/DMMSEVertexNormalWS.h"
#include "Materials/MaterialExpressionVertexNormalWS.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(DMMSEVertexNormalWS)

#define LOCTEXT_NAMESPACE "DMMaterialStageExpressionVertexNormalWS"

UDMMaterialStageExpressionVertexNormalWS::UDMMaterialStageExpressionVertexNormalWS()
	: UDMMaterialStageExpression(
		LOCTEXT("VertexNormalWS", "Vertex Normal (WS)"),
		UMaterialExpressionVertexNormalWS::StaticClass()
	)
{
	Menus.Add(EDMExpressionMenu::Geometry);
	Menus.Add(EDMExpressionMenu::WorldSpace);

	OutputConnectors.Add({0, LOCTEXT("Normal", "Normal"), EDMValueType::VT_Float3_XYZ});
}

#undef LOCTEXT_NAMESPACE
