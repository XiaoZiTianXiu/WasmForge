// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "UObject/Class.h"

/**
 * Carries reflected structs through C2PA data as text.
 *
 * The same path .ini files use, which is what makes the result legible in a viewer that knows nothing about Unreal:
 * a payload reads as (Prop=Value,Nested=(Prop=Value)) rather than as bytes.
 *
 * Text is also what makes the payloads survive engine versions, because the reflection system's own rules do the work:
 * a property the reader does not know is skipped, a property the writer did not record keeps the reader's default, and
 * a renamed property is followed through [CoreRedirects]. Between them, a struct can gain fields without older readers
 * failing, provided every new field's default means what its absence used to.
 *
 * What that does not cover is a field whose meaning changed rather than its name, which parses cleanly into something
 * wrong. Which shape a manifest's payloads are in is therefore stated once, by the com.epicgames.unreal.engine
 * assertion, rather than by each of them.
 */
namespace UE::ProvenanceC2PA::StructPayloadUtils
{
/**
 * @param InValue The struct to export. Must be an instance of InStruct.
 * @return InValue as struct text, always at least "()". Every property is written, including ones holding their
 * default, so that what a reader gets back does not depend on the defaults it was built with.
 */
FString ExportToText(const UScriptStruct& InStruct, const void* InValue);

/**
 * Reads back what ExportToText wrote.
 *
 * A partial read counts as success: properties this build does not know are skipped and ones the text did not carry
 * keep the value OutValue arrived with. Only text that could not be parsed at all fails.
 *
 * @param OutValue Must be an instance of InStruct, already constructed. Written property by property, so a failure can
 * leave it holding part of the text. Do not use it unless this returned true.
 * @return Whether the text parsed. The reason for a failure is already logged.
 */
bool ImportFromText(const UScriptStruct& InStruct, const FString& InText, void* OutValue);

template<typename StructType>
FString ExportToText(const StructType& InValue)
{
	return ExportToText(*StructType::StaticStruct(), &InValue);
}

template<typename StructType>
bool ImportFromText(const FString& InText, StructType& OutValue)
{
	return ImportFromText(*StructType::StaticStruct(), InText, &OutValue);
}
}
