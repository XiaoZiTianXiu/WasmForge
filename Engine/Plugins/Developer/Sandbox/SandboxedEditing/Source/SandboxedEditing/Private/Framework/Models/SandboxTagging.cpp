// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SandboxTagging.h"

#include "Data/SandboxMetaData.h"
#include "Utils/BuiltInTags.h"

namespace UE::SandboxedEditing
{
bool IsOwnedBySandboxedEditing(const FFileSandboxCore_SandboxMetaData& InMetaData)
{
	return InMetaData.Tags.Contains(SandboxedEditingTag.Resolve());
}

bool CanBeShownBySandboxedEditing(const FFileSandboxCore_SandboxMetaData& InMetaData)
{
	return IsOwnedBySandboxedEditing(InMetaData) 
		|| InMetaData.Tags.Contains(FileSandboxCore::Tag_CommandLineSandbox.Resolve());
}

void MarkOwnedBySandboxedEditing(FFileSandboxCore_SandboxMetaData& InMetaData)
{
	InMetaData.Tags.Add(SandboxedEditingTag.Resolve());
}
}
