// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if 0

#include "CoreMinimal.h"

struct FSerializeOverrideContext
{
	enum class EType
	{
		OBJECT,
		PROPERTIES,
	};

	EType					Type;
	const class UObject*	Object;
	class FArchive*			Archive;
};

extern COREUOBJECT_API bool (*GSerializeOverride)(const FSerializeOverrideContext&);

#define UE_SERIALIZE_INTERNAL(What, ...) \
	if (GSerializeOverride \
		&& GSerializeOverride(FSerializeOverrideContext{ \
			.Type=FSerializeOverrideContext::EType::What, \
			__VA_ARGS__}) \
		); else

#define USE_SERIALIZE_HOOKS

#else

#define UE_SERIALIZE_INTERNAL(...)

#endif
