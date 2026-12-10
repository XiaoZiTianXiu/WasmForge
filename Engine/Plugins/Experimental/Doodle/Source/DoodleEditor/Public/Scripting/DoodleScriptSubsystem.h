// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/Set.h"
#include "Containers/UnrealString.h"
#include "EditorSubsystem.h"
#include "Math/Vector2D.h"
#include "Misc/Guid.h"
#include "Scripting/DoodleScriptTypes.h"
#include "Templates/FunctionFwd.h"
#include "Templates/UniquePtr.h"
#include "ToolsetCore/ToolsetProvider.h"
#include "ToolsetCore/ToolsetRegistration.h"
#include "UObject/ObjectKey.h"
#include "DoodleScriptSubsystem.generated.h"

#define UE_API DOODLEEDITOR_API

class FText;

namespace UE::Doodle
{

class UDoodleSceneObject;
struct FDoodleScene;
struct FPrimitiveDesc;

/**
 * Draws doodles, which are 2D drawings of lines, shapes and arrows shown over a viewport and in other supported contexts.
 *
 * A scene holds the primitives of one drawing.
 *
 * OpenLevelEditorOverlay and GetLevelEditorScene return the drawing over the level editor viewport.
 * OpenDebugCanvas and GetDebugCanvasScene return the drawing of the debug canvas tab, which shows a drawing on its own.
 *
 * GetScenes returns the scenes of other owners, for example the doodle tracks of a level sequence.
 * A typical use is to call OpenLevelEditorOverlay, then the Add functions, then GetSceneInfo to read the scene back.
 *
 * Points and sizes are in view box units, and (0, 0) is the top left corner.
 * The level editor and debug canvas drawings are 1920 by 1080 units, fitted to their view.
 * Primitives are named by the ids that the Add functions and GetSceneInfo return. Erased parts of primitives are not described.
 *
 * Every change is one undo step. Errors raise, with a message starting with "[Code:Argument]".
 * This subsystem does not save the assets it changes.
 */
UCLASS(MinimalAPI)
class UDoodleScriptSubsystem : public UEditorSubsystem, public IToolsetProvider
{
	GENERATED_BODY()

public:
	//~ Begin USubsystem
	virtual void Initialize(FSubsystemCollectionBase& InCollection) override;
	virtual void Deinitialize() override;
	//~ End USubsystem

	//~ Begin IToolsetProvider
	virtual bool UsesInstanceDispatch() const override;
	virtual UObject* ResolveToolDispatchTarget() const override;
	//~ End IToolsetProvider

	/**
	 * Returns the doodle scenes registered within a scope. The level editor drawing is not one of them.
	 * @param Scope Owners register their scenes within this object.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "Doodle")
	UE_API TArray<FDoodleScriptSceneEntry> GetScenes(UObject* Scope) const;

	/** Returns whether the doodle overlay is open on the active level editor viewport. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "Doodle")
	UE_API bool IsLevelEditorOverlayOpen() const;

	/**
	 * Opens the doodle overlay on the active level editor viewport, unless it is open already, and returns its drawing.
	 * The drawing is lost when the overlay closes. Opening the overlay is not undoable.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Doodle")
	UE_API UDoodleSceneObject* OpenLevelEditorOverlay();

	/** Returns the drawing of the doodle overlay on the active level editor viewport. Raises error if the overlay is not open. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "Doodle")
	UE_API UDoodleSceneObject* GetLevelEditorScene() const;

	/** Returns whether the doodle debug canvas tab is open. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "Doodle")
	UE_API bool IsDebugCanvasOpen() const;

	/**
	 * Opens the doodle debug canvas tab, unless it is open already, and returns its drawing.
	 * The drawing is lost when the tab closes. Opening the tab is not undoable.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Doodle")
	UE_API UDoodleSceneObject* OpenDebugCanvas();

	/** Returns the drawing of the doodle debug canvas tab. Raises error if the tab is not open. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "Doodle")
	UE_API UDoodleSceneObject* GetDebugCanvasScene() const;

	/**
	 * Returns the primitives of a scene.
	 * @param Scene The function reads this scene.
	 * @param MaxPrimitives The function returns at most this many primitives. With 0, it only sets NumPrimitives.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "Doodle")
	UE_API FDoodleScriptSceneInfo GetSceneInfo(UDoodleSceneObject* Scene, int32 MaxPrimitives = 1000) const;

	/**
	 * Removes every primitive and erased part of a scene.
	 * @param Scene The function clears this scene.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Doodle")
	UE_API void ClearScene(UDoodleSceneObject* Scene);

	/**
	 * Adds a straight line on top of the scene.
	 * @param Scene The function adds the line to this scene.
	 * @param Start The line starts at this point.
	 * @param End The line ends at this point.
	 * @param Brush The function draws the line with this brush.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Doodle")
	UE_API FDoodleScriptPrimitiveInfo AddLine(UDoodleSceneObject* Scene, FVector2D Start, FVector2D End, const FDoodleScriptBrush& Brush);

	/**
	 * Adds an arrow from Start to End on top of the scene.
	 * @param Scene The function adds the arrow to this scene.
	 * @param Start The arrow starts at this point.
	 * @param End The arrow ends at this point, where its head is.
	 * @param bBidirectional If true, the arrow has a head at both ends.
	 * @param Brush The function draws the arrow with this brush.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Doodle")
	UE_API FDoodleScriptPrimitiveInfo AddArrow(UDoodleSceneObject* Scene, FVector2D Start, FVector2D End, bool bBidirectional, const FDoodleScriptBrush& Brush);

	/**
	 * Adds a line along points on top of the scene, like a pen stroke.
	 * @param Scene The function adds the line to this scene.
	 * @param Points The line goes through these points in order. There must be at least one point, and a single point draws a dot.
	 * @param Brush The function draws the line with this brush.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Doodle")
	UE_API FDoodleScriptPrimitiveInfo AddFreeLine(UDoodleSceneObject* Scene, const TArray<FVector2D>& Points, const FDoodleScriptBrush& Brush);

	/**
	 * Adds a closed shape along points on top of the scene.
	 * @param Scene The function adds the shape to this scene.
	 * @param Points The outline of the shape goes through these points in order. There must be at least three points.
	 * @param FillOpacity The function fills the shape with the brush color at this opacity, from 0 to 1. Zero means no fill.
	 * @param Brush The function draws the outline with this brush.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Doodle")
	UE_API FDoodleScriptPrimitiveInfo AddLasso(UDoodleSceneObject* Scene, const TArray<FVector2D>& Points, float FillOpacity, const FDoodleScriptBrush& Brush);

	/**
	 * Adds a rectangle on top of the scene.
	 * @param Scene The function adds the rectangle to this scene.
	 * @param TopLeft This is the top left corner of the rectangle.
	 * @param Size The rectangle has this width and height, which must not be negative.
	 * @param FillOpacity The function fills the rectangle with the brush color at this opacity, from 0 to 1. Zero means no fill.
	 * @param Brush The function draws the outline with this brush.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Doodle")
	UE_API FDoodleScriptPrimitiveInfo AddRectangle(UDoodleSceneObject* Scene, FVector2D TopLeft, FVector2D Size, float FillOpacity, const FDoodleScriptBrush& Brush);

	/**
	 * Adds an ellipse on top of the scene.
	 * @param Scene The function adds the ellipse to this scene.
	 * @param Center This is the center of the ellipse.
	 * @param Radius The ellipse has this radius on each axis, which must not be negative.
	 * @param FillOpacity The function fills the ellipse with the brush color at this opacity, from 0 to 1. Zero means no fill.
	 * @param Brush The function draws the outline with this brush.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Doodle")
	UE_API FDoodleScriptPrimitiveInfo AddEllipse(UDoodleSceneObject* Scene, FVector2D Center, FVector2D Radius, float FillOpacity, const FDoodleScriptBrush& Brush);

	/**
	 * Adds a triangle on top of the scene.
	 * @param Scene The function adds the triangle to this scene.
	 * @param PointA This is the first corner of the triangle.
	 * @param PointB This is the second corner of the triangle.
	 * @param PointC This is the third corner of the triangle.
	 * @param FillOpacity The function fills the triangle with the brush color at this opacity, from 0 to 1. Zero means no fill.
	 * @param Brush The function draws the outline with this brush.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Doodle")
	UE_API FDoodleScriptPrimitiveInfo AddTriangle(UDoodleSceneObject* Scene, FVector2D PointA, FVector2D PointB, FVector2D PointC, float FillOpacity, const FDoodleScriptBrush& Brush);

	/**
	 * Moves primitives of a scene and returns them.
	 * @param Scene The function moves primitives of this scene.
	 * @param PrimitiveIds The function moves the primitives with these ids. Each id must name a primitive of the scene.
	 * @param Offset The primitives move by this distance, in view box units.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Doodle")
	UE_API TArray<FDoodleScriptPrimitiveInfo> MovePrimitives(UDoodleSceneObject* Scene, const TArray<FGuid>& PrimitiveIds, FVector2D Offset);

	/**
	 * Removes primitives from a scene.
	 * @param Scene The function removes primitives from this scene.
	 * @param PrimitiveIds The function removes the primitives with these ids. Each id must name a primitive of the scene.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Doodle")
	UE_API void RemovePrimitives(UDoodleSceneObject* Scene, const TArray<FGuid>& PrimitiveIds);

	/**
	 * Returns the objects that primitives of a scene are drawn over, as the level editor viewport shows them, in the order of the ids.
	 * A closed shape counts its inside, filled or not. A free line counts the areas it encloses, for example a circle drawn around an object.
	 * Primitives that enclose an area only together each count that area, for example a stroke that closes the gap in another.
	 * An arrow also returns the objects around its tips, which it points at.
	 * Instances that share a component, such as the foliage of one type, return their actor and component once. BSP surfaces return the model of their level.
	 * Only the object in front at each pixel is found. Erased parts of the primitives still count.
	 * Raises if the doodle overlay on the level editor viewport does not draw the scene.
	 * @param Scene The function reads this scene.
	 * @param PrimitiveIds The function returns the objects under the primitives with these ids. Each id must name a primitive of the scene.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "Doodle")
	UE_API TArray<FDoodleScriptPrimitiveObjects> GetObjectsUnderPrimitives(UDoodleSceneObject* Scene, const TArray<FGuid>& PrimitiveIds) const;

private:
	/** Changes the scene as one undo step. InModify returns whether it changed the scene. */
	void ModifyScene(UDoodleSceneObject& InScene, const FText& InDescription, TFunctionRef<bool(FDoodleScene&)> InModify);

	/**
	 * Adds a primitive to the scene as one undo step and returns its info.
	 * InAdd adds the primitive with the given desc and returns its index.
	 */
	FDoodleScriptPrimitiveInfo AddPrimitive(UDoodleSceneObject& InScene, const FText& InDescription, EDoodleScriptPrimitiveType InType, TFunctionRef<int32(FDoodleScene&, const FPrimitiveDesc&)> InAdd);

	/** Keeps the functions registered as MCP tools while the subsystem lives */
	TUniquePtr<UE::Toolset::FToolsetRegistration> ToolsetRegistration;

	/** Transaction that the scenes below last stored their undo in */
	FGuid UndoTransactionId;

	/** Scenes whose undo is stored in the transaction above, holding their scene from before it */
	TSet<FObjectKey> UndoStoredScenes;
};

} // UE::Doodle

#undef UE_API
