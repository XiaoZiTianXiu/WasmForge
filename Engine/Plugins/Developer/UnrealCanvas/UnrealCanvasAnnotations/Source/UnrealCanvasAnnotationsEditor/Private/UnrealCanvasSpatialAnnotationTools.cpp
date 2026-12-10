// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasSpatialAnnotationTools.h"
#include "UnrealCanvasSpatialAnnotationActor.h"
#include "UnrealCanvasSpatialAnnotationComponent.h"
#include "UnrealCanvasSpatialAnnotationOps.h"

#include "GameFramework/Actor.h"
#include "Editor.h"
#include "ScopedTransaction.h"
#include "LevelEditorViewport.h"
#include "SceneView.h"
#include "JsonDomBuilder.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "ModelContextProtocolToolResults.h"

#include "SceneCaptureService.h"
#include "UnrealCanvasProxyTypes.h"
#include "UnrealCanvasGBufferCapture.h"
#include "ImageUtils.h"
#include "UnrealClient.h"
#include "RenderingThread.h"
#include "Misc/Paths.h"
#include "Misc/DateTime.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"

using UE::ModelContextProtocol::MakeErrorResult;
using UE::ModelContextProtocol::MakeTextResult;

namespace
{
	FString SerializeJson(const FJsonDomBuilder::FObject& Obj)
	{
		FString Out;
		TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Out);
		FJsonSerializer::Serialize(Obj.AsJsonObject(), Writer);
		return Out;
	}

	bool TryGetVector3Field(const TSharedPtr<FJsonObject>& Obj, const TCHAR* Field, FVector& OutVec)
	{
		const TArray<TSharedPtr<FJsonValue>>* Arr = nullptr;
		if (!Obj.IsValid() || !Obj->TryGetArrayField(Field, Arr) || !Arr || Arr->Num() < 3)
		{
			return false;
		}
		double X = 0.0, Y = 0.0, Z = 0.0;
		if (!(*Arr)[0]->TryGetNumber(X) || !(*Arr)[1]->TryGetNumber(Y) || !(*Arr)[2]->TryGetNumber(Z))
		{
			return false;
		}
		OutVec = FVector(X, Y, Z);
		return true;
	}

	// 'group' is optional, so "not supplied" must be skipped while "supplied as 9" must be reported.
	enum class EGroupField : uint8 { Absent, Invalid, Ok };

	EGroupField TryGetGroupField(const TSharedPtr<FJsonObject>& Obj, const TCHAR* Field, EUnrealCanvasAnnotationGroup& OutGroup)
	{
		const TSharedPtr<FJsonValue> Value = Obj.IsValid() ? Obj->TryGetField(Field) : nullptr;
		if (!Value.IsValid() || Value->Type == EJson::Null)
		{
			return EGroupField::Absent;
		}
		// Require a real JSON number: TryGetNumberField would turn `true` into 1.0 and accept it.
		if (Value->Type != EJson::Number)
		{
			return EGroupField::Invalid;
		}
		const double GroupValue = Value->AsNumber();
		// Range-check before narrowing: converting a value outside int32 is undefined.
		if (!(GroupValue >= 1.0 && GroupValue <= static_cast<double>(UnrealCanvasAnnotationGroups::Count)))
		{
			return EGroupField::Invalid;
		}
		// The schema says integer, so reject fractions rather than rounding 2.7 into group 3.
		if (GroupValue != FMath::TruncToDouble(GroupValue))
		{
			return EGroupField::Invalid;
		}
		OutGroup = static_cast<EUnrealCanvasAnnotationGroup>(static_cast<int32>(GroupValue) - 1);
		return EGroupField::Ok;
	}

	FModelContextProtocolToolResult BadGroupError()
	{
		return MakeErrorResult(FString::Printf(
			TEXT("'group' must be an integer between 1 and %d."), UnrealCanvasAnnotationGroups::Count));
	}

	void WriteAnnotationJson(UUnrealCanvasSpatialAnnotationComponent* C, FJsonDomBuilder::FObject& OutObj)
	{
		UnrealCanvasSpatialAnnotation::WriteAnnotationCoreJson(C, OutObj);

		// An annotation on a scene actor sits where it was created, so its target's location is the useful one.
		const AActor* LocationActor = C->HasTarget() ? C->GetResolvedTargetActor() : C->GetOwner();
		if (LocationActor)
		{
			const FVector Loc = LocationActor->GetActorLocation();
			FJsonDomBuilder::FArray LocArr;
			LocArr.Add(Loc.X); LocArr.Add(Loc.Y); LocArr.Add(Loc.Z);
			OutObj.Set(TEXT("location"), LocArr);
		}
		if (const AActor* Owner = C->GetOwner())
		{
			OutObj.Set(TEXT("actorPath"), Owner->GetPathName());
		}
		if (C->HasTarget())
		{
			TStringBuilder<256> Locator;
			C->Target.ToString(Locator);
			OutObj.Set(TEXT("target"), Locator.ToString());
			OutObj.Set(TEXT("resolved"), C->GetResolvedTarget() != nullptr);
		}
		OutObj.Set(TEXT("renderPath"),
			C->RenderPath == EUnrealCanvasAnnotationRenderPath::ProxyPass ? TEXT("proxy") : TEXT("scene_stencil"));
	}

	// Fetches the editor world; on failure fills OutError and returns false.
	bool GetEditorWorldOrError(UWorld*& OutWorld, FModelContextProtocolToolResult& OutError)
	{
		OutWorld = UnrealCanvasSpatialAnnotation::GetEditorWorld();
		if (!OutWorld)
		{
			OutError = MakeErrorResult(TEXT("No editor world available."));
			return false;
		}
		return true;
	}

	// Parses the required "id" string field as a GUID; on failure fills OutError and returns false.
	bool ParseIdOrError(const TSharedPtr<FJsonObject>& Params, FGuid& OutId, FModelContextProtocolToolResult& OutError)
	{
		FString IdStr;
		if (!Params->TryGetStringField(TEXT("id"), IdStr) || !FGuid::Parse(IdStr, OutId))
		{
			OutError = MakeErrorResult(TEXT("'id' is required and must be a valid GUID."));
			return false;
		}
		return true;
	}

	// Schema shared by tools that take no input: { "type": "object", "properties": {} }.
	TSharedPtr<FJsonObject> MakeEmptyObjectSchema()
	{
		FJsonDomBuilder::FObject Schema;
		Schema.Set(TEXT("type"), TEXT("object"));
		FJsonDomBuilder::FObject Properties;
		Schema.Set(TEXT("properties"), Properties);
		return Schema.AsJsonObject().ToSharedPtr();
	}

	// ExtraDescription is appended to the shared colour-list description; only Place passes one.
	FJsonDomBuilder::FObject MakeGroupSchemaProp(const FString& ExtraDescription = FString())
	{
		FJsonDomBuilder::FObject GroupProp;
		GroupProp.Set(TEXT("type"), TEXT("integer"));
		// Bounds in the schema, not just the prose: this is what the model builds its arguments from.
		GroupProp.Set(TEXT("minimum"), 1);
		GroupProp.Set(TEXT("maximum"), UnrealCanvasAnnotationGroups::Count);
		GroupProp.Set(TEXT("description"),
			FString(TEXT("Colour group 1-8 (1 red, 2 blue, 3 green, 4 orange, 5 pink, 6 purple, 7 cyan, 8 lime).")) + ExtraDescription);
		return GroupProp;
	}

}

FString FUnrealCanvasPlaceAnnotationTool::GetDescription() const
{
	return TEXT("Automation helper: spawn a proxy cube carrying a 3D annotation into the "
	            "open editor world (users place regions with the Spatial Annotation Doodle mode in the "
	            "viewport, and review them in the Annotations list). The cube saves "
	            "with the level unless the user turned off Persist New Annotations To Level, in which "
	            "case it is RF_Transient and never saved. 'prompt' is required. Optional 'group' "
	            "(integer 1-8; the annotation's colour group: 1 red, 2 blue, 3 green, 4 orange, "
	            "5 pink, 6 purple, 7 cyan, 8 lime; defaults to the active group, which the Spatial "
	            "Annotation mode's Group menu sets), 'location' "
	            "[x,y,z], 'rotation' [pitch,yaw,roll], 'scale' (cm). Without 'location' the cube "
	            "spawns in front of the active perspective camera. Returns { id, objectId, actorPath }.");
}

TSharedPtr<FJsonObject> FUnrealCanvasPlaceAnnotationTool::GetInputJsonSchema() const
{
	FJsonDomBuilder::FObject Schema;
	Schema.Set(TEXT("type"), TEXT("object"));

	FJsonDomBuilder::FObject PromptProp;
	PromptProp.Set(TEXT("type"), TEXT("string"));
	PromptProp.Set(TEXT("description"), TEXT("The spatial prompt bound to this annotation."));

	FJsonDomBuilder::FObject LocationItems;
	LocationItems.Set(TEXT("type"), TEXT("number"));
	FJsonDomBuilder::FObject LocationProp;
	LocationProp.Set(TEXT("type"), TEXT("array"));
	LocationProp.Set(TEXT("items"), LocationItems);
	LocationProp.Set(TEXT("description"), TEXT("Optional world location [x, y, z] (cm); omit to spawn in front of the active perspective camera."));

	FJsonDomBuilder::FObject RotationItems;
	RotationItems.Set(TEXT("type"), TEXT("number"));
	FJsonDomBuilder::FObject RotationProp;
	RotationProp.Set(TEXT("type"), TEXT("array"));
	RotationProp.Set(TEXT("items"), RotationItems);
	RotationProp.Set(TEXT("description"), TEXT("Optional rotation [pitch, yaw, roll] (degrees)."));

	FJsonDomBuilder::FObject ScaleProp;
	ScaleProp.Set(TEXT("type"), TEXT("number"));
	ScaleProp.Set(TEXT("description"), TEXT("Optional proxy scale (cm)."));

	FJsonDomBuilder::FObject Properties;
	Properties.Set(TEXT("prompt"), PromptProp);
	Properties.Set(TEXT("group"), MakeGroupSchemaProp(TEXT(" Defaults to the active group, which the Spatial Annotation mode's Group menu sets.")));
	Properties.Set(TEXT("location"), LocationProp);
	Properties.Set(TEXT("rotation"), RotationProp);
	Properties.Set(TEXT("scale"), ScaleProp);
	Schema.Set(TEXT("properties"), Properties);

	FJsonDomBuilder::FArray Required;
	Required.Add(TEXT("prompt"));
	Schema.Set(TEXT("required"), Required);

	return Schema.AsJsonObject().ToSharedPtr();
}

FModelContextProtocolToolResult FUnrealCanvasPlaceAnnotationTool::Run(const TSharedPtr<FJsonObject>& Params)
{
	if (!Params.IsValid())
	{
		return MakeErrorResult(TEXT("Missing params."));
	}

	FString Prompt;
	if (!Params->TryGetStringField(TEXT("prompt"), Prompt) || Prompt.IsEmpty())
	{
		return MakeErrorResult(TEXT("'prompt' is required."));
	}

	UWorld* World = nullptr;
	FModelContextProtocolToolResult WorldError;
	if (!GetEditorWorldOrError(World, WorldError))
	{
		return WorldError;
	}

	FVector Location;
	if (!TryGetVector3Field(Params, TEXT("location"), Location))
	{
		Location = UnrealCanvasSpatialAnnotation::DefaultSpawnLocation();
	}

	FRotator Rotation = FRotator::ZeroRotator;
	FVector RotVec;
	if (TryGetVector3Field(Params, TEXT("rotation"), RotVec))
	{
		Rotation = FRotator(RotVec.X, RotVec.Y, RotVec.Z);
	}

	double Scale = 0.0;
	Params->TryGetNumberField(TEXT("scale"), Scale);

	// Parse before spawning: rejecting afterwards left an orphan proxy with no id to remove it by.
	EUnrealCanvasAnnotationGroup Group = EUnrealCanvasAnnotationGroup::Group1;
	const EGroupField PlaceGroupField = TryGetGroupField(Params, TEXT("group"), Group);
	if (PlaceGroupField == EGroupField::Invalid)
	{
		return BadGroupError();
	}

	// 'scale' is the proxy's size in cm against a 100 cm basic shape.
	const FTransform Transform(Rotation, Location, FVector(Scale > 0.0 ? Scale / 100.0 : 1.0));
	UUnrealCanvasSpatialAnnotationComponent* Annotation = UnrealCanvasSpatialAnnotation::PlaceAnnotation(
		World, Transform, Prompt,
		PlaceGroupField == EGroupField::Ok ? TOptional<EUnrealCanvasAnnotationGroup>(Group) : TOptional<EUnrealCanvasAnnotationGroup>(),
		EUnrealCanvasAnnotationShape::Cube);
	if (!Annotation)
	{
		return MakeErrorResult(TEXT("Failed to spawn the annotation proxy."));
	}

	FJsonDomBuilder::FObject Result;
	Result.Set(TEXT("id"),        Annotation->Id.ToString(EGuidFormats::DigitsWithHyphens));
	Result.Set(TEXT("objectId"),  Annotation->ObjectId);
	Result.Set(TEXT("actorPath"), Annotation->GetOwner()->GetPathName());
	return MakeTextResult(SerializeJson(Result));
}

FString FUnrealCanvasListAnnotationsTool::GetDescription() const
{
	return TEXT("List every 3D annotation in the open editor world (placed proxies and annotated "
	            "existing actors) with id, objectId, prompt, color, world location, render path and "
	            "'actorPath' (the annotation's own hidden actor). An annotation on an existing actor also "
	            "carries 'target' (a Universal Object Locator string) and 'resolved' (false while the "
	            "target is not loaded or no longer exists). "
	            "This is the read-only feed Unreal Canvas gathers; it does not author annotations.");
}

TSharedPtr<FJsonObject> FUnrealCanvasListAnnotationsTool::GetInputJsonSchema() const
{
	return MakeEmptyObjectSchema();
}

FModelContextProtocolToolResult FUnrealCanvasListAnnotationsTool::Run(const TSharedPtr<FJsonObject>&)
{
	UWorld* World = nullptr;
	FModelContextProtocolToolResult WorldError;
	if (!GetEditorWorldOrError(World, WorldError))
	{
		return WorldError;
	}

	TArray<UUnrealCanvasSpatialAnnotationComponent*> All;
	UnrealCanvasSpatialAnnotation::CollectAnnotations(World, All);

	FJsonDomBuilder::FArray Annotations;
	for (UUnrealCanvasSpatialAnnotationComponent* C : All)
	{
		if (!C)
		{
			continue;
		}
		FJsonDomBuilder::FObject Obj;
		WriteAnnotationJson(C, Obj);
		Annotations.Add(Obj);
	}

	FJsonDomBuilder::FObject Result;
	Result.Set(TEXT("annotations"), Annotations);
	return MakeTextResult(SerializeJson(Result));
}

FString FUnrealCanvasUpdateAnnotationTool::GetDescription() const
{
	return TEXT("Update a 3D annotation by id. Optional 'prompt' (string) and 'group' (integer 1-8; "
	            "the colour group: 1 red, 2 blue, 3 green, 4 orange, 5 pink, 6 purple, 7 cyan, 8 lime). "
	            "Returns the updated annotation.");
}

TSharedPtr<FJsonObject> FUnrealCanvasUpdateAnnotationTool::GetInputJsonSchema() const
{
	FJsonDomBuilder::FObject Schema;
	Schema.Set(TEXT("type"), TEXT("object"));

	FJsonDomBuilder::FObject IdProp;
	IdProp.Set(TEXT("type"), TEXT("string"));
	IdProp.Set(TEXT("description"), TEXT("Annotation id (from Place3DAnnotation / List3DAnnotations)."));

	FJsonDomBuilder::FObject PromptProp;
	PromptProp.Set(TEXT("type"), TEXT("string"));
	PromptProp.Set(TEXT("description"), TEXT("Optional new spatial prompt for the annotation."));

	FJsonDomBuilder::FObject Properties;
	Properties.Set(TEXT("id"), IdProp);
	Properties.Set(TEXT("prompt"), PromptProp);
	Properties.Set(TEXT("group"), MakeGroupSchemaProp());
	Schema.Set(TEXT("properties"), Properties);

	FJsonDomBuilder::FArray Required;
	Required.Add(TEXT("id"));
	Schema.Set(TEXT("required"), Required);

	return Schema.AsJsonObject().ToSharedPtr();
}

FModelContextProtocolToolResult FUnrealCanvasUpdateAnnotationTool::Run(const TSharedPtr<FJsonObject>& Params)
{
	if (!Params.IsValid())
	{
		return MakeErrorResult(TEXT("Missing params."));
	}

	FGuid Id;
	FModelContextProtocolToolResult IdError;
	if (!ParseIdOrError(Params, Id, IdError))
	{
		return IdError;
	}

	UWorld* World = nullptr;
	FModelContextProtocolToolResult WorldError;
	if (!GetEditorWorldOrError(World, WorldError))
	{
		return WorldError;
	}

	UUnrealCanvasSpatialAnnotationComponent* C = UnrealCanvasSpatialAnnotation::FindAnnotationById(World, Id);
	if (!C)
	{
		return MakeErrorResult(TEXT("Annotation not found for the given id."));
	}

	// Parse before writing: rejecting afterwards left the annotation half-updated behind an error.
	EUnrealCanvasAnnotationGroup Group = EUnrealCanvasAnnotationGroup::Group1;
	const EGroupField UpdateGroupField = TryGetGroupField(Params, TEXT("group"), Group);
	if (UpdateGroupField == EGroupField::Invalid)
	{
		return BadGroupError();
	}

	FString Prompt;
	UnrealCanvasSpatialAnnotation::UpdateAnnotation(
		C,
		Params->TryGetStringField(TEXT("prompt"), Prompt) ? TOptional<FString>(Prompt) : TOptional<FString>(),
		UpdateGroupField == EGroupField::Ok ? TOptional<EUnrealCanvasAnnotationGroup>(Group) : TOptional<EUnrealCanvasAnnotationGroup>());

	FJsonDomBuilder::FObject Result;
	WriteAnnotationJson(C, Result);
	return MakeTextResult(SerializeJson(Result));
}

FString FUnrealCanvasRemoveAnnotationTool::GetDescription() const
{
	return TEXT("Remove a 3D annotation by id. Destroys the annotation's own hidden actor; an annotated "
	            "existing actor stays and loses its matte marking.");
}

TSharedPtr<FJsonObject> FUnrealCanvasRemoveAnnotationTool::GetInputJsonSchema() const
{
	FJsonDomBuilder::FObject Schema;
	Schema.Set(TEXT("type"), TEXT("object"));

	FJsonDomBuilder::FObject IdProp;
	IdProp.Set(TEXT("type"), TEXT("string"));
	IdProp.Set(TEXT("description"), TEXT("Annotation id to remove."));

	FJsonDomBuilder::FObject Properties;
	Properties.Set(TEXT("id"), IdProp);
	Schema.Set(TEXT("properties"), Properties);

	FJsonDomBuilder::FArray Required;
	Required.Add(TEXT("id"));
	Schema.Set(TEXT("required"), Required);

	return Schema.AsJsonObject().ToSharedPtr();
}

FModelContextProtocolToolResult FUnrealCanvasRemoveAnnotationTool::Run(const TSharedPtr<FJsonObject>& Params)
{
	if (!Params.IsValid())
	{
		return MakeErrorResult(TEXT("Missing params."));
	}

	FGuid Id;
	FModelContextProtocolToolResult IdError;
	if (!ParseIdOrError(Params, Id, IdError))
	{
		return IdError;
	}

	UWorld* World = nullptr;
	FModelContextProtocolToolResult WorldError;
	if (!GetEditorWorldOrError(World, WorldError))
	{
		return WorldError;
	}

	UUnrealCanvasSpatialAnnotationComponent* C = UnrealCanvasSpatialAnnotation::FindAnnotationById(World, Id);
	if (!C)
	{
		return MakeErrorResult(TEXT("Annotation not found for the given id."));
	}

	bool bRemoved = false;
	{
		const FScopedTransaction Transaction(
			NSLOCTEXT("UnrealCanvasSpatialAnnotation", "RemoveAnnotationTx", "Remove Unreal Canvas Annotation"));
		bRemoved = UnrealCanvasSpatialAnnotation::RemoveAnnotation(C);
		// RemoveAnnotation deselects without notifying, so a single removal fires it itself.
		if (bRemoved && GEditor)
		{
			GEditor->NoteSelectionChange();
		}
	}

	FString IdStr;
	Params->TryGetStringField(TEXT("id"), IdStr);

	FJsonDomBuilder::FObject Result;
	// Reported, not assumed: Destroy() can decline.
	Result.Set(TEXT("removed"), bRemoved);
	Result.Set(TEXT("id"), IdStr);
	return MakeTextResult(SerializeJson(Result));
}

FString FUnrealCanvasRemoveSelectedAnnotationsTool::GetDescription() const
{
	return TEXT("Remove the selected annotations and every annotation of the actors currently selected in "
	            "the editor -- the inverse of annotating a selection. Each annotation's own hidden actor is "
	            "destroyed; selected scene actors stay. "
	            "Returns 'removed' (count). Use Remove3DAnnotation when you have a specific annotation id. "
	            "Whole-scene removal is the Clear All command of the Spatial Annotation Doodle mode, and "
	            "the Annotations list removes the annotations selected in it. ClearAllStencils only "
	            "clears stencil state and removes no annotations.");
}

TSharedPtr<FJsonObject> FUnrealCanvasRemoveSelectedAnnotationsTool::GetInputJsonSchema() const
{
	return MakeEmptyObjectSchema();
}

FModelContextProtocolToolResult FUnrealCanvasRemoveSelectedAnnotationsTool::Run(const TSharedPtr<FJsonObject>&)
{
	UWorld* World = nullptr;
	FModelContextProtocolToolResult WorldError;
	if (!GetEditorWorldOrError(World, WorldError))
	{
		return WorldError;
	}

	const int32 Removed = UnrealCanvasSpatialAnnotation::RemoveAnnotationsFromSelectedActors(World);

	FJsonDomBuilder::FObject Result;
	Result.Set(TEXT("removed"), Removed);
	return MakeTextResult(SerializeJson(Result));
}

FString FUnrealCanvasGatherVisibleAnnotationsTool::GetDescription() const
{
	return TEXT("Gather the 3D annotations in the current view. Every annotation carries 'id', "
	            "'objectId', 'prompt', 'color', 'colorName', 'group' (1-8, the key "
	            "IsolateAnnotationGroup takes), and the flags 'inView' (frustum only), 'visible' "
	            "(in frustum AND its colour group shown, so an isolate/show call moves it) and "
	            "'visibleStencil' (occlusion-tested stencil presence; use this for true visibility). "
	            "Six more are present ONLY when the annotation's bounds project in front of the "
	            "camera - a weaker test than 'inView', so they can be present alongside "
	            "inView:false - and are omitted entirely otherwise: normalized (percentage 0..1) "
	            "screen rect + center ('screenRect'/'screenCenter'), pixel-space rect + center "
	            "('screenRectPx'/'screenCenterPx'), and 'screenRegion'/'contextPrompt'. The pixel "
	            "pair is in rendered-frame pixels - origin at the top-left of the rendered frame, "
	            "which excludes any aspect-ratio letterbox/pillarbox bars. "
	            "Always at top level: 'stencilActive' (whether the viewport capture/stream is live, so "
	            "consumers know when 'visibleStencil' applies), 'matteCount' (objects feeding the "
	            "matte; 0 means the stream is not producing one), and 'viewSize' {w,h}, which is that "
	            "frame's size when a scene view was available (so screenCenterPx == screenCenter * "
	            "viewSize), a best-effort viewport size when there was no scene view, and {0,0} when "
	            "no viewport is available. Top level when a scene view named the "
	            "frame, absent otherwise: 'viewRect' {x,y,w,h}, the same frame in viewport-absolute "
	            "device pixels, for consumers that composite against the whole viewport. This is "
	            "the read-only feed Unreal Canvas pulls for the annotation pin.");
}

TSharedPtr<FJsonObject> FUnrealCanvasGatherVisibleAnnotationsTool::GetInputJsonSchema() const
{
	return MakeEmptyObjectSchema();
}

FModelContextProtocolToolResult FUnrealCanvasGatherVisibleAnnotationsTool::Run(const TSharedPtr<FJsonObject>&)
{
	UWorld* World = nullptr;
	FModelContextProtocolToolResult WorldError;
	if (!GetEditorWorldOrError(World, WorldError))
	{
		return WorldError;
	}
	return MakeTextResult(UnrealCanvasSpatialAnnotation::GatherVisibleAnnotationsJson(World));
}

FString FUnrealCanvasIsolateAnnotationGroupTool::GetDescription() const
{
	return TEXT("Solo one annotation colour group in the annotations/matte AOV: show group 'group' "
	            "(integer 1-8; 1 red, 2 blue, 3 green, 4 orange, 5 pink, 6 purple, 7 cyan, 8 lime) and "
	            "hide the rest, so the streamed annotation guide shows a single target. Also makes that "
	            "group active, so a Place3DAnnotation without 'group' lands in it. Use this to "
	            "apply annotations one group at a time; call ShowAllAnnotationGroups to restore.");
}

TSharedPtr<FJsonObject> FUnrealCanvasIsolateAnnotationGroupTool::GetInputJsonSchema() const
{
	FJsonDomBuilder::FObject Schema;
	Schema.Set(TEXT("type"), TEXT("object"));

	FJsonDomBuilder::FObject Properties;
	Properties.Set(TEXT("group"), MakeGroupSchemaProp());
	Schema.Set(TEXT("properties"), Properties);

	FJsonDomBuilder::FArray Required;
	Required.Add(TEXT("group"));
	Schema.Set(TEXT("required"), Required);

	return Schema.AsJsonObject().ToSharedPtr();
}

FModelContextProtocolToolResult FUnrealCanvasIsolateAnnotationGroupTool::Run(const TSharedPtr<FJsonObject>& Params)
{
	if (!Params.IsValid())
	{
		return MakeErrorResult(TEXT("Missing params."));
	}

	EUnrealCanvasAnnotationGroup Group = EUnrealCanvasAnnotationGroup::Group1;
	const EGroupField IsolateGroupField = TryGetGroupField(Params, TEXT("group"), Group);
	if (IsolateGroupField == EGroupField::Absent)
	{
		return MakeErrorResult(TEXT("'group' is required and must be an integer 1-8."));
	}
	if (IsolateGroupField == EGroupField::Invalid)
	{
		return BadGroupError();
	}

	const int32 GroupNumber = static_cast<int32>(Group) + 1;
	UnrealCanvasSpatialAnnotation::IsolateAnnotationGroup(GroupNumber);

	FJsonDomBuilder::FObject Result;
	Result.Set(TEXT("isolatedGroup"), GroupNumber);
	return MakeTextResult(SerializeJson(Result));
}

FString FUnrealCanvasShowAllAnnotationGroupsTool::GetDescription() const
{
	return TEXT("Restore visibility of every annotation colour group in the annotations/matte AOV, "
	            "undoing a prior IsolateAnnotationGroup. Call after an iterative per-group pass.");
}

TSharedPtr<FJsonObject> FUnrealCanvasShowAllAnnotationGroupsTool::GetInputJsonSchema() const
{
	return MakeEmptyObjectSchema();
}

FModelContextProtocolToolResult FUnrealCanvasShowAllAnnotationGroupsTool::Run(const TSharedPtr<FJsonObject>&)
{
	UnrealCanvasSpatialAnnotation::SetAllAnnotationGroupsVisible(true);

	FJsonDomBuilder::FObject Result;
	Result.Set(TEXT("showAll"), true);
	return MakeTextResult(SerializeJson(Result));
}

FString FUnrealCanvasSetVisibleAnnotationGroupsTool::GetDescription() const
{
	return TEXT("Show a specific SET of annotation colour groups in the annotations/matte AOV and hide the "
	            "rest: pass 'groups' as an array of integers 1-8 (1 red, 2 blue, 3 green, 4 orange, 5 pink, "
	            "6 purple, 7 cyan, 8 lime), e.g. [1,2] to show only groups 1 and 2. Use this to view or edit "
	            "several groups together; IsolateAnnotationGroup solos exactly one, ShowAllAnnotationGroups restores all.");
}

TSharedPtr<FJsonObject> FUnrealCanvasSetVisibleAnnotationGroupsTool::GetInputJsonSchema() const
{
	FJsonDomBuilder::FObject Schema;
	Schema.Set(TEXT("type"), TEXT("object"));

	FJsonDomBuilder::FObject Items;
	Items.Set(TEXT("type"), TEXT("integer"));
	Items.Set(TEXT("minimum"), 1);
	Items.Set(TEXT("maximum"), UnrealCanvasAnnotationGroups::Count);

	FJsonDomBuilder::FObject GroupsProp;
	GroupsProp.Set(TEXT("type"), TEXT("array"));
	GroupsProp.Set(TEXT("items"), Items);
	GroupsProp.Set(TEXT("description"),
		TEXT("Colour groups to show (each 1-8). All groups not listed are hidden; an empty array hides every group."));

	FJsonDomBuilder::FObject Properties;
	Properties.Set(TEXT("groups"), GroupsProp);
	Schema.Set(TEXT("properties"), Properties);

	FJsonDomBuilder::FArray Required;
	Required.Add(TEXT("groups"));
	Schema.Set(TEXT("required"), Required);

	return Schema.AsJsonObject().ToSharedPtr();
}

FModelContextProtocolToolResult FUnrealCanvasSetVisibleAnnotationGroupsTool::Run(const TSharedPtr<FJsonObject>& Params)
{
	const TArray<TSharedPtr<FJsonValue>>* Arr = nullptr;
	if (!Params.IsValid() || !Params->TryGetArrayField(TEXT("groups"), Arr) || !Arr)
	{
		return MakeErrorResult(TEXT("'groups' is required and must be an array of integers 1-8."));
	}

	// Invalid entries are rejected, not dropped: dropping would quietly show less than was asked for.
	TArray<int32> GroupNumbers;
	for (const TSharedPtr<FJsonValue>& Value : *Arr)
	{
		// Require a real JSON number, as the scalar 'group' parser does: `true` would enter as group 1.
		if (!Value.IsValid() || Value->Type != EJson::Number)
		{
			return MakeErrorResult(FString::Printf(
				TEXT("'groups' entries must be numbers between 1 and %d."), UnrealCanvasAnnotationGroups::Count));
		}
		const double Num = Value->AsNumber();
		// Range-check before narrowing, as the scalar 'group' parser does.
		if (!(Num >= 1.0 && Num <= static_cast<double>(UnrealCanvasAnnotationGroups::Count)))
		{
			return MakeErrorResult(FString::Printf(
				TEXT("'groups' entries must be between 1 and %d (got %f)."), UnrealCanvasAnnotationGroups::Count, Num));
		}
		// Integral only, matching the scalar 'group' parser: the schema says integer.
		if (Num != FMath::TruncToDouble(Num))
		{
			return MakeErrorResult(FString::Printf(
				TEXT("'groups' entries must be integers (got %f)."), Num));
		}
		const int32 GroupNumber = static_cast<int32>(Num);
		GroupNumbers.AddUnique(GroupNumber);
	}

	UnrealCanvasSpatialAnnotation::SetVisibleAnnotationGroups(GroupNumbers);

	GroupNumbers.Sort();
	FJsonDomBuilder::FArray VisibleArr;
	for (int32 GroupNumber : GroupNumbers)
	{
		VisibleArr.Add(GroupNumber);
	}
	FJsonDomBuilder::FObject Result;
	Result.Set(TEXT("visibleGroups"), VisibleArr);
	return MakeTextResult(SerializeJson(Result));
}
