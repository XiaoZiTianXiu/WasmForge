// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if WITH_C2PA

#include "C2pa/Format/EDigitalSourceTypeC2PA.h"
#include "Containers/StringFwd.h"
#include "Misc/Optional.h"
#include "Provenance/Data/Generic/SourceTypes/ECreationSourceType.h"
#include "Provenance/Data/Generic/SourceTypes/EGenerativeEditType.h"
#include "Provenance/Data/Generic/SourceTypes/EHumanEditType.h"
#include "Provenance/Data/Generic/SourceTypes/EPlacedSourceType.h"

/**
 * Translates between how Unreal describes the work an action records and the IRI a manifest states it with.
 *
 * Kept behind functions rather than written at each site because the library's own type for this field has an untagged
 * catch-all for anything it does not recognise: a misspelt IRI is not an error, it is signed verbatim with no feedback
 * of any kind. One table that the compiler checks is the only defence available.
 *
 * Every vocabulary funnels through EDigitalSourceTypeC2PA, so there is exactly one place an IRI is written down. The
 * narrow vocabularies exist to stop a caller stating something untrue of the action it is recording; they are not
 * separate sets of IRIs, and several of them name the same one.
 *
 * **Reading back therefore needs the action's name as well as its IRI.** compositeWithTrainedAlgorithmicMedia is a
 * generative edit on a c2pa.edited and a generative placement on a c2pa.placed, and nothing but the action says which.
 * That is why the reverse mappings below come one per vocabulary rather than as a single lookup.
 *
 * Note that these are http, not https, however wrong that looks. @see https://cv.iptc.org/newscodes/digitalsourcetype
 */
namespace UE::ProvenanceC2PA::DigitalSourceTypeUtils
{
/** @return The IRI naming InSourceType, or empty for Other, which describes an IRI rather than naming one. */
FStringView ToIri(EDigitalSourceTypeC2PA InSourceType);

/** @return What a manifest should state about an asset created without a generative model. */
EDigitalSourceTypeC2PA ToDigitalSourceType(AssetProvenance::ECreationSourceType InSourceType);

/** @return What a manifest should state about an edit performed without a generative model. */
EDigitalSourceTypeC2PA ToDigitalSourceType(AssetProvenance::EHumanEditType InEditType);

/**
 * @return What a manifest should state about a generative edit.
 *
 * Also what a generative *creation* states, which takes no vocabulary of its own: an asset a model produced from nothing
 * is the same claim as a pass that regenerated one whole. @see AiCreationSourceType.
 */
EDigitalSourceTypeC2PA ToDigitalSourceType(AssetProvenance::EGenerativeEditType InEditType);

/**
 * @return What a manifest should state about a placement, or unset when it should state nothing at all.
 *
 * Unset for a placement a person performed, and it means "write no field" rather than "write an empty one". There is no
 * generative involvement to disclose, and a manifest states this only where there is - the same reason a format
 * conversion says nothing about it either.
 */
TOptional<EDigitalSourceTypeC2PA> ToDigitalSourceType(AssetProvenance::EPlacedSourceType InSourceType);

/**
 * @return What InIri says about how the work was performed, or Other for an IRI this build does not model.
 *
 * Other rather than unset, because an IRI nobody here recognises is still something the manifest states - the vocabulary
 * is IPTC's and grows independently of Unreal. Absence of the field is the caller's to notice; this is only handed a
 * value that is present.
 */
EDigitalSourceTypeC2PA FindDigitalSourceType(FStringView InIri);

/**
 * @return Whether InSourceType says a generative model performed the work.
 *
 * The standard's own signal, so it holds for manifests Unreal did not write, and it stays true where a model was used
 * and nothing was disclosed about it.
 */
bool IsGenerative(EDigitalSourceTypeC2PA InSourceType);

/** @return What InSourceType says about a creation, or unset if it describes something else - a generative creation included. */
TOptional<AssetProvenance::ECreationSourceType> FindCreationSourceType(EDigitalSourceTypeC2PA InSourceType);

/** @return What InSourceType says about an edit performed without a model, or unset if it describes something else. */
TOptional<AssetProvenance::EHumanEditType> FindHumanEditType(EDigitalSourceTypeC2PA InSourceType);

/** @return What InSourceType says about a generative edit, or unset if it describes something else. */
TOptional<AssetProvenance::EGenerativeEditType> FindGenerativeEditType(EDigitalSourceTypeC2PA InSourceType);

/** @return What InSourceType says about a placement, or unset if it describes something else. @see the note on the absent field. */
TOptional<AssetProvenance::EPlacedSourceType> FindPlacedSourceType(EDigitalSourceTypeC2PA InSourceType);
}

#endif // WITH_C2PA
