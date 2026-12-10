// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

// Copyright 2021 Nicholas Frechette. All Rights Reserved.

#include "CoreMinimal.h"

#if WITH_EDITORONLY_DATA

class UAnimationCompressionLibraryDatabase;

/** A central database monitor that ensures database instances have their mappings up to date. */
namespace EditorDatabaseMonitor
{
	void RegisterMonitor();
	void UnregisterMonitor();

	void MarkDirty(UAnimationCompressionLibraryDatabase* Database);
}

#endif
