// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/HierarchicalLogArchive.h"

#include "Misc/StringBuilder.h"

FHierarchicalLogArchive::FHierarchicalLogArchive(FArchive& InInnerArchive)
	: FArchiveProxy(InInnerArchive)
	, Indentation(0)
{
}

void FHierarchicalLogArchive::WriteLine(const FString& InLine, bool bIndent)
{
	TAnsiStringBuilder<512> Builder;

	if (Indentation > 0)
	{
		for (int i = 0; i < Indentation - 1; ++i)
		{
			Builder << " |  ";
		}

		Builder << " |-";

		if (bIndent)
		{
			Builder << "-";
		}
		else
		{
			Builder << " ";
		}
	}
	
	if (bIndent)
	{
		Builder << "[+] ";
	}

	Builder << InLine;
	Builder << LINE_TERMINATOR_ANSI;

	Serialize(Builder.GetData(), Builder.Len() * sizeof(ANSICHAR));
}
