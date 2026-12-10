// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Provenance/Data/Unreal/ICapturedIngredient.h"
#include "Provenance/Errors/CaptureAsIngredientError.h"
#include "Templates/SharedPointer.h"
#include "Templates/ValueOrError.h"

namespace UE::AssetProvenance
{
class IProvenanceReader;

/**
 * Allows reading the provenance data a content file (png, jpeg, mp4, etc.) carries, exactly as it carries it.
 *
 * Nothing here writes: no manifest is started, no action is recorded, and the file is not converted into Unreal's
 * representation of anything. What comes back reports the file and no more. @see IProvenanceStandard::ReadEmbedded.
 *
 * **The version Read() names as active is the one the file was signed with**, and every version behind it is one the
 * file's own history carries. That is the difference from IDataProvenance, where the active version is the one
 * still being built and every signed version is behind it - and it is what makes this the right way to find out what a
 * file says rather than what an asset holding it would say.
 */
class IContentFileProvenance
{
public:

	/**
	 * @return Object to use for reading every version of the content the file's provenance describes, newest first from
	 * the one it was signed with.
	 */
	virtual const IProvenanceReader& Read() const = 0;

	/**
	 * Converts this file into an ingredient that you can reference from an asset to indicate that it is composed of this
	 * file.
	 *
	 * The same terms as IDataProvenance::CaptureAsIngredient: the bytes are meaningful only to the standard that
	 * produced them, the capture owns its memory and may outlive this object, and IActionBuilder::AddIngredient is what
	 * normally calls it. Nothing has to be signed first - a file on disk holds no unsigned changes to sign.
	 *
	 * @see IActionBuilder::AddIngredientFromFile, which records a file as an ingredient without a capture at all. Use
	 * that where the file is all you are holding; use this where you already read its provenance and want the ingredient
	 * to be the version you read.
	 *
	 * @return The ingredient, or why one could not be produced. The reason for a failure is also logged.
	 */
	virtual TValueOrError<TSharedRef<ICapturedIngredient>, FCaptureAsIngredientError> CaptureAsIngredient() = 0;

	virtual ~IContentFileProvenance() = default;
};
}
