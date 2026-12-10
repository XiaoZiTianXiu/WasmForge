// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/ArrayView.h"
#include "Containers/UnrealString.h"

namespace UE::DisplayCluster::MonitorEditor::Private
{
	/** A node's stream as scripts name it, with a description that tells streams of the same name apart */
	struct FStreamEntry
	{
		FString Name;
		FString Description;
	};

	/**
	 * The index of the only stream named StreamName, or INDEX_NONE with OutError: the node has no such stream, or several
	 * of its streams share the name, which then can't pick one (OutError lists them).
	 */
	int32 FindUniqueStream(TConstArrayView<FStreamEntry> Streams, const FString& NodeId, const FString& StreamName, FString& OutError);
}
