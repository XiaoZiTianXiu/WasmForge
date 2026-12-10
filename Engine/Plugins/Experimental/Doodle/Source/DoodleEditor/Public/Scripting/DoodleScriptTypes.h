// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "HAL/Platform.h"
#include "Math/Color.h"
#include "Math/Vector2D.h"
#include "Misc/Guid.h"
#include "Tools/DoodleSlateToolSettings.h"
#include "UObject/ObjectPtr.h"
#include "DoodleScriptTypes.generated.h"

namespace UE::Doodle
{

class UDoodleSceneObject;

/** Kind of a doodle primitive */
UENUM(meta = (PythonType))
enum class EDoodleScriptPrimitiveType : uint8
{
	/** A straight line between two points */
	Line,
	/** A line drawn along points, like a pen stroke */
	FreeLine,
	/** A closed shape drawn along points, which can be filled */
	Lasso,
	Ellipse,
	Rectangle,
	Triangle,
	Arrow,
};

/** The size and color a primitive is drawn with */
USTRUCT(meta = (PythonType))
struct FDoodleScriptBrush
{
	GENERATED_BODY()

	/** Width of the line in view box units */
	UPROPERTY(meta = (PythonReadWrite))
	float Size = BrushSizeMedium;

	/** Color of the line. Its alpha is the opacity of the line. */
	UPROPERTY(meta = (PythonReadWrite))
	FLinearColor Color = FLinearColor::White;
};

/** A primitive of a doodle scene */
USTRUCT(meta = (PythonType))
struct FDoodleScriptPrimitiveInfo
{
	GENERATED_BODY()

	/** Id that the functions taking primitive ids accept */
	UPROPERTY(meta = (PythonReadOnly))
	FGuid Id;

	UPROPERTY(meta = (PythonReadOnly))
	EDoodleScriptPrimitiveType Type = EDoodleScriptPrimitiveType::Line;

	/** Primitives with a higher draw order are drawn on top. */
	UPROPERTY(meta = (PythonReadOnly))
	int64 DrawOrder = 0;

	/**
	 * Points of the primitive in view box units, where they are drawn.
	 * A line or an arrow has its start and its end. A triangle has its three corners.
	 * A free line or a lasso has the points along it. A rectangle has its top left corner, and an ellipse has its center.
	 */
	UPROPERTY(meta = (PythonReadOnly))
	TArray<FVector2D> Points;

	/** Width and height of a rectangle, or the radius on each axis of an ellipse. It is zero for other primitives. */
	UPROPERTY(meta = (PythonReadOnly))
	FVector2D Size = FVector2D::ZeroVector;

	UPROPERTY(meta = (PythonReadOnly))
	FDoodleScriptBrush Brush;

	/** Opacity of the fill of a rectangle, ellipse, triangle or lasso, from 0 to 1. Zero means no fill. */
	UPROPERTY(meta = (PythonReadOnly))
	float FillOpacity = 0.f;

	/** True if an arrow has a head at both ends */
	UPROPERTY(meta = (PythonReadOnly))
	bool bBidirectional = false;
};

/** The primitives of a doodle scene */
USTRUCT(meta = (PythonType))
struct FDoodleScriptSceneInfo
{
	GENERATED_BODY()

	/** Number of primitives in the scene, including those past the limit on Primitives */
	UPROPERTY(meta = (PythonReadOnly))
	int32 NumPrimitives = 0;

	/** Primitives of the scene from bottom to top, up to the limit the caller gave */
	UPROPERTY(meta = (PythonReadOnly))
	TArray<FDoodleScriptPrimitiveInfo> Primitives;

	/** True if parts of the primitives are erased. Primitives does not describe the erased parts. */
	UPROPERTY(meta = (PythonReadOnly))
	bool bHasErasedParts = false;
};

/** A doodle scene registered within a scope */
USTRUCT(meta = (PythonType))
struct FDoodleScriptSceneEntry
{
	GENERATED_BODY()

	/** The scene, which the functions taking a scene accept */
	UPROPERTY(meta = (PythonReadOnly))
	TObjectPtr<UDoodleSceneObject> Scene;

	/** Name of the scene that the editor shows */
	UPROPERTY(meta = (PythonReadOnly))
	FString DisplayName;

	/** True if new drawings go into this scene */
	UPROPERTY(meta = (PythonReadOnly))
	bool bActive = false;
};

/** An object that a primitive is drawn over */
USTRUCT(meta = (PythonType))
struct FDoodleScriptCoveredObject
{
	GENERATED_BODY()

	/** The object, for example an actor */
	UPROPERTY(meta = (PythonReadOnly))
	TObjectPtr<UObject> Object;

	/** The part of the object that is drawn over, for example one of the actor's components, or None */
	UPROPERTY(meta = (PythonReadOnly))
	TObjectPtr<UObject> Subobject;

	/** Name of the object that the editor shows, for example the label of an actor */
	UPROPERTY(meta = (PythonReadOnly))
	FString Label;

	/** Share of the primitive's area that the object is drawn under, from 0 to 1 */
	UPROPERTY(meta = (PythonReadOnly))
	float PrimitiveCoverage = 0.f;

	/** Share of the object's pixels in the viewport that the primitive is drawn over, from 0 to 1. Only the parts of the object that the viewport shows count. It is 1 for an object drawn around. */
	UPROPERTY(meta = (PythonReadOnly))
	float ObjectCoverage = 0.f;
};

/** The objects that one primitive is drawn over */
USTRUCT(meta = (PythonType))
struct FDoodleScriptPrimitiveObjects
{
	GENERATED_BODY()

	/** Id of the primitive */
	UPROPERTY(meta = (PythonReadOnly))
	FGuid Id;

	/** True if the primitive covers an inside, alone or together with the other primitives */
	UPROPERTY(meta = (PythonReadOnly))
	bool bCoversInside = false;

	/** Objects under the primitive, sorted from the highest object coverage. Ties are sorted from the highest primitive coverage. */
	UPROPERTY(meta = (PythonReadOnly))
	TArray<FDoodleScriptCoveredObject> Objects;

	/** Objects around the tips of an arrow, which the arrow points at, sorted the same way as Objects. It is empty for other primitives. */
	UPROPERTY(meta = (PythonReadOnly))
	TArray<FDoodleScriptCoveredObject> PointedObjects;
};

} // UE::Doodle
