// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Dom/JsonObject.h"

/**
 * Optional-field readers for the JSON documents this module parses.
 *
 * Every Unreal Canvas payload -- canvas, node-kind manifest, service registry -- omits fields rather than
 * spelling out nulls and falses, so "absent" is the common case and each reader answers with a
 * harmless zero value instead of an error. The engine's own `TryGet*Field` calls do that already;
 * what they don't do is read as an expression, and a parser written from them alone turns into
 * three lines per field.
 *
 * This header exists because two parsers had grown their own private copies of the same four
 * helpers with subtly different signatures (`TSharedPtr<FJsonObject>` in one, `const FJsonObject&`
 * in the other), and a third parser was about to add a fourth copy. Both spellings live here as
 * overloads so a caller uses whichever it already holds.
 */
namespace UnrealCanvasJson
{
	inline FString ReadString(const FJsonObject& Obj, const TCHAR* Field)
	{
		FString Out;
		Obj.TryGetStringField(Field, Out);
		return Out;
	}

	inline FString ReadString(const TSharedPtr<FJsonObject>& Obj, const TCHAR* Field)
	{
		return Obj.IsValid() ? ReadString(*Obj, Field) : FString();
	}

	/** Unset rather than 0 when absent: a numeric param's `min` genuinely means "unbounded below"
	 *  when it is missing, and 0 is a real value it could also declare. */
	inline TOptional<double> ReadNumber(const FJsonObject& Obj, const TCHAR* Field)
	{
		double Value = 0.0;
		if (Obj.TryGetNumberField(Field, Value))
		{
			return Value;
		}
		return TOptional<double>();
	}

	inline TOptional<double> ReadNumber(const TSharedPtr<FJsonObject>& Obj, const TCHAR* Field)
	{
		return Obj.IsValid() ? ReadNumber(*Obj, Field) : TOptional<double>();
	}

	/** Optional bool; absent means false, which is how these documents spell a false flag. */
	inline bool ReadFlag(const FJsonObject& Obj, const TCHAR* Field)
	{
		bool bValue = false;
		return Obj.TryGetBoolField(Field, bValue) && bValue;
	}

	inline bool ReadFlag(const TSharedPtr<FJsonObject>& Obj, const TCHAR* Field)
	{
		return Obj.IsValid() && ReadFlag(*Obj, Field);
	}

	/** A string array, skipping entries that are not strings. Absent field yields an empty array --
	 *  the callers treat "no options" and "field missing" identically. */
	inline TArray<FString> ReadStringArray(const FJsonObject& Obj, const TCHAR* Field)
	{
		TArray<FString> Out;
		const TArray<TSharedPtr<FJsonValue>>* Array = nullptr;
		if (!Obj.TryGetArrayField(Field, Array) || !Array)
		{
			return Out;
		}
		for (const TSharedPtr<FJsonValue>& Entry : *Array)
		{
			FString Value;
			if (Entry.IsValid() && Entry->TryGetString(Value))
			{
				Out.Add(MoveTemp(Value));
			}
		}
		return Out;
	}

	inline TArray<FString> ReadStringArray(const TSharedPtr<FJsonObject>& Obj, const TCHAR* Field)
	{
		return Obj.IsValid() ? ReadStringArray(*Obj, Field) : TArray<FString>();
	}

	/**
	 * An array field's object entries, skipping anything that is not an object.
	 *
	 * The skip is not tidiness: damaged documents are common enough that a null in `nodes` survives a
	 * save, so every walk over a document array has to tolerate one -- and returning only the valid
	 * entries lets a caller loop without a per-entry validity check, which is the check that gets
	 * forgotten.
	 *
	 * Here rather than private to a parser because two of them had grown a character-identical copy,
	 * and the unity build is what found it -- an anonymous namespace is per-TU until several files are
	 * concatenated into one, at which point two identical helpers are a redefinition error. That is a
	 * build break standing in for a real duplication, so the answer is one copy, not two names.
	 */
	inline TArray<TSharedPtr<FJsonObject>> ReadObjectArray(const TSharedPtr<FJsonObject>& Obj, const TCHAR* Field)
	{
		TArray<TSharedPtr<FJsonObject>> Out;
		const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
		if (!Obj.IsValid() || !Obj->TryGetArrayField(Field, Values) || !Values)
		{
			return Out;
		}

		Out.Reserve(Values->Num());
		for (const TSharedPtr<FJsonValue>& Value : *Values)
		{
			const TSharedPtr<FJsonObject>* Entry = nullptr;
			if (Value.IsValid() && Value->TryGetObject(Entry) && Entry && Entry->IsValid())
			{
				Out.Add(*Entry);
			}
		}
		return Out;
	}

	/** An integer field, clamped through double the way JSON carries it. Unset when absent. */
	inline TOptional<int32> ReadInt(const FJsonObject& Obj, const TCHAR* Field)
	{
		const TOptional<double> Value = ReadNumber(Obj, Field);
		return Value.IsSet() ? TOptional<int32>(FMath::RoundToInt(Value.GetValue())) : TOptional<int32>();
	}

	inline TSharedPtr<FJsonValue> CloneValue(const TSharedPtr<FJsonValue>& Value);

	/**
	 * A deep copy that shares no mutable structure with its source.
	 *
	 * Every producer of a new node entry needs this and none of them can use a shallow copy: the
	 * minter must not hand out an object whose `params` alias the cached manifest, and the clipboard
	 * must not hand out an object whose `params` alias the node still on the canvas -- in both cases
	 * an edit to one would land on the other, silently, with no code anywhere that looks wrong.
	 *
	 * Shared here because two callers already had a character-identical private copy and a third was
	 * about to. Recursive with CloneValue, hence the declaration above.
	 */
	inline TSharedPtr<FJsonObject> CloneObject(const TSharedPtr<FJsonObject>& Object)
	{
		if (!Object.IsValid())
		{
			return nullptr;
		}
		TSharedRef<FJsonObject> Copy = MakeShared<FJsonObject>();
		for (const TPair<FJsonObject::FStringType, TSharedPtr<FJsonValue>>& Pair : Object->Values)
		{
			Copy->SetField(Pair.Key, CloneValue(Pair.Value));
		}
		return Copy;
	}

	inline TSharedPtr<FJsonValue> CloneValue(const TSharedPtr<FJsonValue>& Value)
	{
		if (!Value.IsValid())
		{
			return MakeShared<FJsonValueNull>();
		}
		switch (Value->Type)
		{
		case EJson::Object:
			return MakeShared<FJsonValueObject>(CloneObject(Value->AsObject()).ToSharedRef());
		case EJson::Array:
		{
			TArray<TSharedPtr<FJsonValue>> Copy;
			for (const TSharedPtr<FJsonValue>& Element : Value->AsArray())
			{
				Copy.Add(CloneValue(Element));
			}
			return MakeShared<FJsonValueArray>(Copy);
		}
		default:
			return Value; // Scalars are immutable in this DOM; sharing one is safe and free.
		}
	}
}
