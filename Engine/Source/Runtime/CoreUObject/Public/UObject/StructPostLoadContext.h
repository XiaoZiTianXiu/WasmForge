// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Misc/NotNull.h"
#include "UObject/PropertyPathName.h"
#include "UObject/UObjectAnnotation.h"

struct FUObjectSerializeContext;
class UObjectBase;

#if WITH_EDITOR
namespace UE
{
	/**
	 * Request a struct PostLoad during serialization.
	 * This is only valid in the editor.
	 * Use for structs that need to do fix up logic after all objects have been loaded.
	 */
	class UE_INTERNAL FStructPostLoadContext
	{
	public:
		/** Struct PostLoad request annotation. */
		struct FAnnotation
		{
			bool IsDefault() const
			{
				return !bHasInvalidPropertyPathName && StructPaths.Num() == 0;
			}

			/** The property path of the struct that request a PostLoad. **/
			TArray<FPropertyPathName, TInlineAllocator<1>> StructPaths;

			/** The serialize context doesn't contain a valid property path. */
			bool bHasInvalidPropertyPathName = false;
		};

	public:
		COREUOBJECT_API static FStructPostLoadContext& Get();

		/** A struct request a post load. */
		COREUOBJECT_API bool RequestPostLoad(TNotNull<const FUObjectSerializeContext*> Context);

		/** Run the PostLoad on any request for the object. */
		COREUOBJECT_API void OnPostLoad(TNotNull<UObject*> Object);

	private:
		FUObjectAnnotationSparse<FAnnotation, true/*bAutoRemove*/> Annotations;
	};
}
#endif