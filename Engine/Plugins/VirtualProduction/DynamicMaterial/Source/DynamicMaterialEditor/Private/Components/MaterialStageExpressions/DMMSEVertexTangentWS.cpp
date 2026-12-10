// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Components/MaterialStageExpressions/DMMSEVertexTangentWS.h"
#include "Materials/MaterialExpressionVertexTangentWS.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(DMMSEVertexTangentWS)

#define LOCTEXT_NAMESPACE "DMMaterialStageExpressionVertexTangentWS"

UDMMaterialStageExpressionVertexTangentWS::UDMMaterialStageExpressionVertexTangentWS()
	: UDMMaterialStageExpression(
		LOCTEXT("VertexTangentWS", "Vertex Tangent (WS)"),
		UMaterialExpressionVertexTangentWS::StaticClass()
	)
{
	Menus.Add(EDMExpressionMenu::Geometry);
	Menus.Add(EDMExpressionMenu::WorldSpace);

	OutputConnectors.Add({0, LOCTEXT("Tangent", "Tangent"), EDMValueType::VT_Float3_XYZ});
}

#undef LOCTEXT_NAMESPACE
