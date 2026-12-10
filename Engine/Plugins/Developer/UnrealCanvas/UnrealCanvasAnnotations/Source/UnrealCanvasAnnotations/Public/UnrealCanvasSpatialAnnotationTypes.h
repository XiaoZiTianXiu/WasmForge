// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UnrealCanvasSpatialAnnotationTypes.generated.h"

UENUM()
enum class EUnrealCanvasAnnotationRenderPath : uint8
{
	ProxyPass    UMETA(DisplayName = "Proxy Pass"),
	SceneStencil UMETA(DisplayName = "Scene Stencil"),
};

UENUM()
enum class EUnrealCanvasAnnotationDepthMode : uint8
{
	DepthTested UMETA(DisplayName = "Depth Tested"),
	AlwaysOnTop UMETA(DisplayName = "Always On Top"),
};

UENUM()
enum class EUnrealCanvasAnnotationShape : uint8
{
	Cube     UMETA(DisplayName = "Cube"),
	Sphere   UMETA(DisplayName = "Sphere"),
	Cylinder UMETA(DisplayName = "Cylinder"),
	Cone     UMETA(DisplayName = "Cone"),
	Plane    UMETA(DisplayName = "Plane"),
};

namespace UnrealCanvasAnnotationShapes
{
	static constexpr int32 Count = 5;

	inline const TCHAR* MeshPath(EUnrealCanvasAnnotationShape Shape)
	{
		switch (Shape)
		{
		case EUnrealCanvasAnnotationShape::Sphere:   return TEXT("/Engine/BasicShapes/Sphere.Sphere");
		case EUnrealCanvasAnnotationShape::Cylinder: return TEXT("/Engine/BasicShapes/Cylinder.Cylinder");
		case EUnrealCanvasAnnotationShape::Cone:     return TEXT("/Engine/BasicShapes/Cone.Cone");
		case EUnrealCanvasAnnotationShape::Plane:    return TEXT("/Engine/BasicShapes/Plane.Plane");
		case EUnrealCanvasAnnotationShape::Cube:
		default:                               return TEXT("/Engine/BasicShapes/Cube.Cube");
		}
	}

	inline const TCHAR* Name(EUnrealCanvasAnnotationShape Shape)
	{
		switch (Shape)
		{
		case EUnrealCanvasAnnotationShape::Sphere:   return TEXT("Sphere");
		case EUnrealCanvasAnnotationShape::Cylinder: return TEXT("Cylinder");
		case EUnrealCanvasAnnotationShape::Cone:     return TEXT("Cone");
		case EUnrealCanvasAnnotationShape::Plane:    return TEXT("Plane");
		case EUnrealCanvasAnnotationShape::Cube:
		default:                               return TEXT("Cube");
		}
	}
}

UENUM()
enum class EUnrealCanvasAnnotationGroup : uint8
{
	Group1 UMETA(DisplayName = "1 · Red"),
	Group2 UMETA(DisplayName = "2 · Blue"),
	Group3 UMETA(DisplayName = "3 · Green"),
	Group4 UMETA(DisplayName = "4 · Orange"),
	Group5 UMETA(DisplayName = "5 · Pink"),
	Group6 UMETA(DisplayName = "6 · Purple"),
	Group7 UMETA(DisplayName = "7 · Cyan"),
	Group8 UMETA(DisplayName = "8 · Lime"),
};

namespace UnrealCanvasAnnotationGroups
{
	static constexpr int32 Count = 8;

	inline FColor GroupColorSRGB(EUnrealCanvasAnnotationGroup Group)
	{
		switch (Group)
		{
		case EUnrealCanvasAnnotationGroup::Group1: return FColor(0xEF, 0x44, 0x44);
		case EUnrealCanvasAnnotationGroup::Group2: return FColor(0x3B, 0x82, 0xF6);
		case EUnrealCanvasAnnotationGroup::Group3: return FColor(0x22, 0xC5, 0x5E);
		case EUnrealCanvasAnnotationGroup::Group4: return FColor(0xF9, 0x73, 0x16);
		case EUnrealCanvasAnnotationGroup::Group5: return FColor(0xEC, 0x48, 0x99);
		case EUnrealCanvasAnnotationGroup::Group6: return FColor(0x8B, 0x5C, 0xF6);
		case EUnrealCanvasAnnotationGroup::Group7: return FColor(0x06, 0xB6, 0xD4);
		case EUnrealCanvasAnnotationGroup::Group8: return FColor(0x84, 0xCC, 0x16);
		default:                             return FColor::White;
		}
	}

	inline FLinearColor GroupColorLinear(EUnrealCanvasAnnotationGroup Group)
	{
		return FLinearColor::FromSRGBColor(GroupColorSRGB(Group));
	}

	inline const TCHAR* GroupName(EUnrealCanvasAnnotationGroup Group)
	{
		switch (Group)
		{
		case EUnrealCanvasAnnotationGroup::Group1: return TEXT("red");
		case EUnrealCanvasAnnotationGroup::Group2: return TEXT("blue");
		case EUnrealCanvasAnnotationGroup::Group3: return TEXT("green");
		case EUnrealCanvasAnnotationGroup::Group4: return TEXT("orange");
		case EUnrealCanvasAnnotationGroup::Group5: return TEXT("pink");
		case EUnrealCanvasAnnotationGroup::Group6: return TEXT("purple");
		case EUnrealCanvasAnnotationGroup::Group7: return TEXT("cyan");
		case EUnrealCanvasAnnotationGroup::Group8: return TEXT("lime");
		default:                             return TEXT("");
		}
	}

	inline int32 StencilValue(EUnrealCanvasAnnotationGroup Group) { return static_cast<int32>(Group) + 1; }
}
