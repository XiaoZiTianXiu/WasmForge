// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Misc/CoreMiscDefines.h"

UE_DEPRECATED_HEADER(5.8,
	"FActorComponentTypeTag has been removed. Use .From(UE::Editor::DataStorage::ActorCompatibility::ActorComponentTableName) "
	"on the query builder to restrict rows to the actor component table.")
