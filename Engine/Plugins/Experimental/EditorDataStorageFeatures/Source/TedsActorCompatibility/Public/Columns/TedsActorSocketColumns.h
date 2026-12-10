// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Elements/Interfaces/TypedElementDataStorageInterface.h"

#include "TedsActorSocketColumns.generated.h"

/**
 * Column that stores the name of the socket the actor is attached to.
 */
USTRUCT(meta = (DisplayName = "Socket"))
struct FTedsActorSocketColumn final : public FEditorDataStorageColumn
{
	GENERATED_BODY()

	UPROPERTY(meta = (Sortable, Searchable))
	FName AttachedSocket = NAME_None;
};