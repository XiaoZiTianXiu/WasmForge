// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Editor.h"
#include "Engine/World.h"
#include "JsonDomBuilder.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

// Small JSON / editor-world helpers shared between UnrealCanvasBridge MCP tool
// implementations (Cutout/ and Gsplat/ today). Both tool families used to
// carry private anonymous-namespace copies, which collided when the
// buildfarm's `-allmodules -nopch` unity grouping fused them into one TU.
// Defining them once here as `inline` in a named namespace gives a single
// shared symbol per TU and is ODR-safe across translation units.
namespace UE::UnrealCanvasBridge::Private
{
	/** Serialize a JsonDomBuilder object to a flat JSON string. The existing
	 *  Unreal Canvas tools use this exact idiom — TJsonWriter feeds FJsonSerializer
	 *  the FJsonObject view. */
	inline FString SerializeJson(const FJsonDomBuilder::FObject& Obj)
	{
		FString Out;
		TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Out);
		FJsonSerializer::Serialize(Obj.AsJsonObject(), Writer);
		return Out;
	}

	/** Returns the world the editor is currently viewing in the Levels tab. */
	inline UWorld* GetEditorWorld()
	{
		if (GEditor)
		{
			if (FWorldContext* Context = GEditor->GetEditorWorldContext().World()
				? &GEditor->GetEditorWorldContext()
				: nullptr)
			{
				return Context->World();
			}
		}
		return nullptr;
	}

	/** Pulls a 3-element number array out of a JSON field into a FVector.
	 *  Returns true only if the field existed, was a length>=3 array, and every
	 *  element decoded as a number. Leaves OutVec untouched on any miss — so a
	 *  malformed field like ["a","b","c"] reports failure instead of silently
	 *  spawning at the origin. */
	inline bool TryGetVector3Field(const TSharedPtr<FJsonObject>& Obj, const TCHAR* Field, FVector& OutVec)
	{
		const TArray<TSharedPtr<FJsonValue>>* Arr = nullptr;
		if (!Obj.IsValid() || !Obj->TryGetArrayField(Field, Arr) || !Arr || Arr->Num() < 3)
		{
			return false;
		}
		double X = 0.0, Y = 0.0, Z = 0.0;
		if (!(*Arr)[0]->TryGetNumber(X) ||
		    !(*Arr)[1]->TryGetNumber(Y) ||
		    !(*Arr)[2]->TryGetNumber(Z))
		{
			return false;
		}
		OutVec = FVector(X, Y, Z);
		return true;
	}

	/** Common JSON property block: {type, description}. */
	inline FJsonDomBuilder::FObject MakeProp(const TCHAR* Type, const TCHAR* Description)
	{
		FJsonDomBuilder::FObject Prop;
		Prop.Set(TEXT("type"), Type);
		Prop.Set(TEXT("description"), Description);
		return Prop;
	}

	/** Common JSON property block: a 3-number array. */
	inline FJsonDomBuilder::FObject MakeNumArray3Prop(const TCHAR* Description)
	{
		FJsonDomBuilder::FObject Prop = MakeProp(TEXT("array"), Description);
		FJsonDomBuilder::FObject Item;
		Item.Set(TEXT("type"), TEXT("number"));
		Prop.Set(TEXT("items"), Item);
		return Prop;
	}
}
