// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

/* Special meta data used to internally label filter classes. These tags are uses by UFavoriteFilterContainer.
 * Usage: UCLASS(meta = (CommonSnapshotFilter)) or UCLASS(meta = (InternalSnapshotFilter)).
 */
namespace UClassMetaDataDefinitions
{
	/* This filter is shown directly in the favorite filter menu opposed to the native and blueprint filter submenus.
	 * Incompatible with InternalSnapshotFilter.
	 */
	const FName CommonSnapshotFilter("CommonSnapshotFilter");
	/* This filter does not show up in the favorite filter menu.
	 * Incompatible with CommonSnapshotFilter.
	 */
	const FName InternalSnapshotFilter("InternalSnapshotFilter");
}