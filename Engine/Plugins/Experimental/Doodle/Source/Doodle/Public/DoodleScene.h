// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Misc/EnumClassFlags.h"
#include "Primitives/DoodleArrow.h"
#include "Primitives/DoodleEllipse.h"
#include "Primitives/DoodleEraser.h"
#include "Primitives/DoodleFreeLine.h"
#include "Primitives/DoodleLasso.h"
#include "Primitives/DoodleLine.h"
#include "Primitives/DoodleRectangle.h"
#include "Primitives/DoodleTriangle.h"
#include "UObject/Object.h"
#include "DoodleScene.generated.h"

#define UE_API DOODLE_API

namespace UE::Doodle
{

/** Types of change to a scene */
enum class ESceneChangeType : uint8
{
	None = 0,

	/** The scene transforms of primitives changed. */
	Transform = 1 << 0,

	/** The erase data changed. */
	Erase = 1 << 1,

	/** Anything may have changed, so it counts as every type of change */
	Unknown = 0xFF,

	/** Types of change that affect the geometry change id */
	Geometry = Unknown & ~Transform & ~Erase,
};
ENUM_CLASS_FLAGS(ESceneChangeType);

/**
 * Contains all the primitives of a drawing.
 * The space the primitive points are in belongs to whatever views the scene, so that several scenes can share one view box.
 */
USTRUCT()
struct FDoodleScene
{
	GENERATED_BODY()

	/** Changes with every change to the scene */
	FGuid GetChangeId() const
	{
		return ChangeId;
	}

	/** Changes with every geometry change to the scene. */
	UE_API FGuid GetGeometryChangeId() const;

	/** Changes with every change to the erasers of the scene. */
	UE_API FGuid GetEraseChangeId() const;

	/** Changes with every change to the scene transforms of the primitives of the scene. */
	UE_API FGuid GetTransformChangeId() const;

	UE_API void MarkDirty(ESceneChangeType InChangeType = ESceneChangeType::Unknown);

	/** Returns the number of bytes allocated by the arrays of all the primitives */
	UE_API SIZE_T GetAllocatedSize() const;

	UPROPERTY()
	FDoodleLines Lines;

	UPROPERTY()
	FDoodleFreeLines FreeLines;

	UPROPERTY()
	FDoodleLassos Lassos;

	UPROPERTY()
	FDoodleEllipses Ellipses;

	UPROPERTY()
	FDoodleRectangles Rectangles;

	UPROPERTY()
	FDoodleTriangles Triangles;

	UPROPERTY()
	FDoodleArrows Arrows;

	/** Hide areas of the primitives of this scene. Not counted in GetPrimitiveCount. */
	UPROPERTY()
	FDoodleErasers Erasers;

private:
	UPROPERTY()
	FGuid ChangeId;

	/** Caches the id of the last change that affected geometry. If invalid, GetGeometryChangeId() returns ChangeId instead. */
	UPROPERTY()
	FGuid GeometryChangeId;

	/** Caches the id of the last change that affected the erasers. If invalid, GetEraseChangeId() returns ChangeId instead. */
	UPROPERTY()
	FGuid EraseChangeId;

	/** Caches the id of the last change that affected the scene transforms. If invalid, GetTransformChangeId() returns ChangeId instead. */
	UPROPERTY()
	FGuid TransformChangeId;
};

/** Wrapper object for the scene */
UCLASS(MinimalAPI)
class UDoodleSceneObject : public UObject
{
	GENERATED_BODY()

public:
	UE_API const FDoodleScene& GetScene() const;
	UE_API FDoodleScene& GetSceneMutable();

	float GetGlobalOpacity() const
	{
		return GlobalOpacity;
	}
	UE_API void SetGlobalOpacity(float InGlobalOpacity);

	//~ Begin UObject
	UE_API virtual bool IsEditorOnly() const override;
	//~ End UObject

	static UE_API FName GetGlobalOpacityPropertyName();

private:
	/** Not transacted with the object. Transacted via UE::Doodle::FSceneChange instead. */
	UPROPERTY(NonTransactional)
	FDoodleScene Scene;

	UPROPERTY(EditAnywhere, Interp, Transient, Category="Doodle", meta=(ClampMin = "0", ClampMax = "1"))
	float GlobalOpacity = 1.f;
};

} // UE::Doodle

#undef UE_API
