// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "IActionMetaDataBuilder.h"
#include "Provenance/Data/Unreal/IngredientArgs.h"
#include "Provenance/Errors/AddIngredientError.h"
#include "Templates/SharedPointer.h"
#include "Templates/ValueOrError.h"

namespace UE::AssetProvenance
{
class ICapturedIngredient;
struct FIngredientFile;

/**
 * Describes an action that may name the ingredients it acted on, while it is being recorded.
 *
 * Only actions for which naming an ingredient means something get one of these - an edit does not, since an edit that
 * consumed another asset is a placement plus an edit, and the placement is where the ingredient belongs.
 *
 * **How an ingredient relates to the asset is not stated here.** It follows from which action is being recorded -
 * placing composes the asset of it, creating feeds it in - so the same call means the right thing in either place.
 *
 * Nothing is recorded until the callback returns, so an ingredient that could not be accepted leaves the manifest as
 * it was rather than half-describing an action.
 */
class IActionBuilder : public IActionMetaDataBuilder
{
public:

	/**
	 * Names another asset that this action acted on, and records what is known about it.
	 *
	 * @param InCaptured The other asset's provenance data, as taken from IDataProvenance::CaptureAsIngredient.
	 * Captured rather than referenced live, because a reference is a digest of a version and a version has to hold still.
	 * @param InIngredient What to record about it, and which of its custom data is sensitive. Its identifier is what
	 * AddExistingIngredient names it by later, and must be unique among the ingredients this manifest already holds and
	 * among those added to this action. Leaving it empty records a one-off: the ingredient is named for you, and nothing
	 * can name it again.
	 * @return Whether the ingredient was accepted, or why it was not. The reason for a failure is also logged.
	 */
	virtual TValueOrError<void, FAddIngredientError> AddIngredient(
		const TSharedRef<ICapturedIngredient>& InCaptured,
		const FIngredientArgs& InIngredient
		) = 0;

	/**
	 * Names a file that this action acted on, recording the file's own content as the ingredient.
	 *
	 * For the assets that never became Unreal assets: a texture composited straight off disk, a reference image handed to
	 * a model. **Nothing has to be captured and nothing has to be signed first**, unlike AddIngredient - what is recorded
	 * here is the content itself rather than a reference to a version of something, so there is no version that has to
	 * hold still and nothing to hold it.
	 *
	 * A file carrying provenance of its own has it read and carried forward too, so a caller need not find out which kind
	 * of file it is holding. One that carries none is recorded all the same, saying that it went into the asset and that
	 * nothing vouches for where it came from - which is more than a manifest silent about it says, and is what an
	 * ingredient is for.
	 *
	 * @param InFile The content to record, and what it is. **Must stay open until the call recording the action returns**,
	 * which is longer than this callback runs for. @see FIngredientFile.
	 * @param InIngredient What to record about it, on the same terms as AddIngredient. Its Label may be left empty, in
	 * which case FIngredientFile::Name is what a person sees.
	 * @return Whether the ingredient was accepted, or why it was not. The reason for a failure is also logged. Note the
	 * file is not read here, so a failure to read it surfaces as the action failing rather than as an error returned here.
	 */
	virtual TValueOrError<void, FAddIngredientError> AddIngredientFromFile(
		const FIngredientFile& InFile,
		const FIngredientArgs& InIngredient
		) = 0;

	/**
	 * Names an ingredient the manifest already holds, so that this action acts on it too without it being recorded twice.
	 *
	 * For an asset used more than once - placed, and later placed again somewhere else. What was captured the first time
	 * is what both actions point at, which is also what makes them point at the same version of it.
	 *
	 * @param InId The identifier given to FUnrealIngredientData::ID when the ingredient was first recorded.
	 * @return Whether the ingredient was found and accepted, or why it was not. The reason for a failure is also logged.
	 */
	virtual TValueOrError<void, FAddIngredientError> AddExistingIngredient(const FString& InId) = 0;
};
}
