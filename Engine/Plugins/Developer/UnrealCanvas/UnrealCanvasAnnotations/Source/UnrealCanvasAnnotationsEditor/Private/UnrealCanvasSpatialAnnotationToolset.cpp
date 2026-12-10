// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UnrealCanvasSpatialAnnotationToolset.h"

#include "JsonDomBuilder.h"
#include "UnrealCanvasSpatialAnnotationTools.h"
#include "UnrealCanvasSpatialAnnotationTypes.h"
#include "ModelContextProtocolToolResults.h"
#include "Serialization/JsonSerializer.h"

namespace
{
	// Unwraps an MCP result into the text the assistant reads; isError is marked inline, since a
	// plain FString return has no structured error channel.
	FString ResultToText(const FModelContextProtocolToolResult& Result)
	{
		const TSharedPtr<FJsonObject> Object = Result.JsonObject;
		if (!Object.IsValid())
		{
			return TEXT("ERROR: tool returned no result.");
		}

		bool bIsError = false;
		Object->TryGetBoolField(TEXT("isError"), bIsError);
		const TCHAR* const Prefix = bIsError ? TEXT("ERROR: ") : TEXT("");

		const TArray<TSharedPtr<FJsonValue>>* Content = nullptr;
		if (Object->TryGetArrayField(TEXT("content"), Content) && Content && Content->Num() > 0)
		{
			// Join every TEXT block: returning the first truncated multi-block results. These tools
			// emit text only, so a non-text block would be dropped here.
			TArray<FString> Blocks;
			for (const TSharedPtr<FJsonValue>& Entry : *Content)
			{
				const TSharedPtr<FJsonObject>* EntryObject = nullptr;
				FString Text;
				if (Entry.IsValid() && Entry->TryGetObject(EntryObject) && EntryObject
					&& (*EntryObject)->TryGetStringField(TEXT("text"), Text))
				{
					Blocks.Add(MoveTemp(Text));
				}
			}
			if (Blocks.Num() > 0)
			{
				return Prefix + FString::Join(Blocks, TEXT("\n"));
			}
		}

		FString Serialized;
		const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Serialized);
		FJsonSerializer::Serialize(Object.ToSharedRef(), Writer);
		return Prefix + Serialized;
	}

	template <typename ToolType>
	FString RunTool(const TSharedPtr<FJsonObject>& Params)
	{
		ToolType Tool;
		return ResultToText(Tool.Run(Params));
	}

	template <typename ToolType>
	FString RunTool()
	{
		return RunTool<ToolType>(MakeShared<FJsonObject>());
	}

	// TOptional<TArray<double>> would be the obvious signature but does not deserialize: an optional
	// struct does, hence TOptional<FVector>. This helper only writes it back out as an array.
	void SetVectorField(FJsonDomBuilder::FObject& Params, const TCHAR* Field, const TOptional<FVector>& Value)
	{
		if (!Value.IsSet())
		{
			return;
		}

		FJsonDomBuilder::FArray Array;
		Array.Add(Value.GetValue().X);
		Array.Add(Value.GetValue().Y);
		Array.Add(Value.GetValue().Z);
		Params.Set(Field, Array);
	}

	void SetRotatorField(FJsonDomBuilder::FObject& Params, const TCHAR* Field, const TOptional<FRotator>& Value)
	{
		if (!Value.IsSet())
		{
			return;
		}

		FJsonDomBuilder::FArray Array;
		Array.Add(Value.GetValue().Pitch);
		Array.Add(Value.GetValue().Yaw);
		Array.Add(Value.GetValue().Roll);
		Params.Set(Field, Array);
	}

	// Checked here as well as in the MCP tool, so the assistant sees an error about its own argument.
	bool IsValidGroup(int32 Group)
	{
		return Group >= 1 && Group <= UnrealCanvasAnnotationGroups::Count;
	}

	// Formats the bound from the same constant IsValidGroup checks.
	FString BadGroupMessage(const TCHAR* What, int32 Got)
	{
		return FString::Printf(TEXT("ERROR: %s must be between 1 and %d (got %d)."),
			What, UnrealCanvasAnnotationGroups::Count, Got);
	}
}

FString UUnrealCanvasSpatialAnnotationToolset::ListAnnotations()
{
	return RunTool<FUnrealCanvasListAnnotationsTool>();
}

FString UUnrealCanvasSpatialAnnotationToolset::GatherVisibleAnnotations()
{
	return RunTool<FUnrealCanvasGatherVisibleAnnotationsTool>();
}

FString UUnrealCanvasSpatialAnnotationToolset::PlaceAnnotation(
	const FString& Prompt,
	const TOptional<int32> Group,
	const TOptional<FVector> Location,
	const TOptional<FRotator> Rotation,
	const TOptional<double> Scale)
{
	if (Prompt.IsEmpty())
	{
		return TEXT("ERROR: 'Prompt' is required - it is the edit instruction bound to the annotation.");
	}

	FJsonDomBuilder::FObject Params;
	Params.Set(TEXT("prompt"), Prompt);
	if (Group.IsSet())
	{
		if (!IsValidGroup(Group.GetValue()))
		{
			return BadGroupMessage(TEXT("'Group'"), Group.GetValue());
		}
		Params.Set(TEXT("group"), Group.GetValue());
	}
	SetVectorField(Params, TEXT("location"), Location);
	SetRotatorField(Params, TEXT("rotation"), Rotation);
	if (Scale.IsSet() && Scale.GetValue() > 0.0)
	{
		Params.Set(TEXT("scale"), Scale.GetValue());
	}

	return RunTool<FUnrealCanvasPlaceAnnotationTool>(Params.AsJsonObject().ToSharedPtr());
}

FString UUnrealCanvasSpatialAnnotationToolset::UpdateAnnotation(
	const FString& Id,
	const TOptional<FString> Prompt,
	const TOptional<int32> Group)
{
	if (Id.IsEmpty())
	{
		return TEXT("ERROR: 'Id' is required - pass the id from ListAnnotations.");
	}

	FJsonDomBuilder::FObject Params;
	Params.Set(TEXT("id"), Id);
	if (Prompt.IsSet() && !Prompt.GetValue().IsEmpty())
	{
		Params.Set(TEXT("prompt"), Prompt.GetValue());
	}
	if (Group.IsSet())
	{
		if (!IsValidGroup(Group.GetValue()))
		{
			return BadGroupMessage(TEXT("'Group'"), Group.GetValue());
		}
		Params.Set(TEXT("group"), Group.GetValue());
	}

	return RunTool<FUnrealCanvasUpdateAnnotationTool>(Params.AsJsonObject().ToSharedPtr());
}

FString UUnrealCanvasSpatialAnnotationToolset::RemoveAnnotation(const FString& Id)
{
	if (Id.IsEmpty())
	{
		return TEXT("ERROR: 'Id' is required - pass the id from ListAnnotations.");
	}

	FJsonDomBuilder::FObject Params;
	Params.Set(TEXT("id"), Id);
	return RunTool<FUnrealCanvasRemoveAnnotationTool>(Params.AsJsonObject().ToSharedPtr());
}

FString UUnrealCanvasSpatialAnnotationToolset::RemoveAnnotationsFromSelection()
{
	FJsonDomBuilder::FObject Params;
	return RunTool<FUnrealCanvasRemoveSelectedAnnotationsTool>(Params.AsJsonObject().ToSharedPtr());
}

FString UUnrealCanvasSpatialAnnotationToolset::IsolateAnnotationGroup(const int32 Group)
{
	if (!IsValidGroup(Group))
	{
		return BadGroupMessage(TEXT("'Group'"), Group);
	}

	FJsonDomBuilder::FObject Params;
	Params.Set(TEXT("group"), Group);
	return RunTool<FUnrealCanvasIsolateAnnotationGroupTool>(Params.AsJsonObject().ToSharedPtr());
}

FString UUnrealCanvasSpatialAnnotationToolset::SetVisibleAnnotationGroups(const TArray<int32>& Groups)
{
	// Refused though the MCP tool allows it: reflection makes an omitted TArray empty, so "forgot the
	// argument" would blank the overlay and report success.
	if (Groups.IsEmpty())
	{
		return TEXT("ERROR: 'Groups' is empty. List the groups to show, use IsolateAnnotationGroup for a "
			"single one, or ShowAllAnnotationGroups to restore them all.");
	}

	// Invalid entries are rejected, not dropped: dropping would quietly show less than was asked for.
	FJsonDomBuilder::FArray GroupArray;
	for (const int32 Group : Groups)
	{
		if (!IsValidGroup(Group))
		{
			return BadGroupMessage(TEXT("'Groups' entries"), Group);
		}
		GroupArray.Add(Group);
	}

	FJsonDomBuilder::FObject Params;
	Params.Set(TEXT("groups"), GroupArray);
	return RunTool<FUnrealCanvasSetVisibleAnnotationGroupsTool>(Params.AsJsonObject().ToSharedPtr());
}

FString UUnrealCanvasSpatialAnnotationToolset::ShowAllAnnotationGroups()
{
	return RunTool<FUnrealCanvasShowAllAnnotationGroupsTool>();
}
