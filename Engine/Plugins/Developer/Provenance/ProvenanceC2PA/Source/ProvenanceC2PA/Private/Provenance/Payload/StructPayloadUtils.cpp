// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Provenance/Payload/StructPayloadUtils.h"

#include "LogProvenanceC2PA.h"
#include "Misc/StringOutputDevice.h"

namespace UE::ProvenanceC2PA::StructPayloadUtils
{
FString ExportToText(const UScriptStruct& InStruct, const void* InValue)
{
	FString Text;
	// InValue as its own defaults disables delta export, so a property holding its default is still written: what a
	// reader gets back has to be what was recorded and not what this build happens to consider unremarkable. A null
	// defaults would do the opposite and elide every property equal to its type's zero value.
	InStruct.ExportText(Text, InValue, /*Defaults*/ InValue, /*OwnerObject*/ nullptr, PPF_None, /*ExportRootScope*/ nullptr);
	return Text;
}

bool ImportFromText(const UScriptStruct& InStruct, const FString& InText, void* OutValue)
{
	// Collected rather than left to the log, because the reflection system reports a malformed payload here and nowhere
	// else, and "could not be read" on its own says too little to act on.
	FStringOutputDevice Errors;
	if (!InStruct.ImportText(*InText, OutValue, /*OwnerObject*/ nullptr, PPF_None, &Errors, InStruct.GetName()))
	{
		UE_LOGF(LogProvenanceC2PA, Warning, "Could not read %ls out of the C2PA data. %ls", *InStruct.GetName(), *Errors);
		return false;
	}

	// Reached when a property the text named could not be imported into but the payload as a whole parsed. Not a
	// failure: a payload written by another engine version is expected to carry things this one cannot take.
	// A property this build does not have at all is skipped without reaching here, because the reflection system logs
	// that one at Verbose on LogExec, which is off by default. So this does not detect every partial read.
	if (!Errors.IsEmpty())
	{
		UE_LOGF(LogProvenanceC2PA, Verbose, "Read %ls out of the C2PA data, but not all of it. %ls", *InStruct.GetName(), *Errors);
	}

	return true;
}
}
