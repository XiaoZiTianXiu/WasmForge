// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if WITH_C2PA

#include "C2pa/C2paFFI.h"
#include "C2pa/Format/EDigitalSourceTypeC2PA.h"
#include "Containers/ArrayView.h"
#include "Containers/StringView.h"
#include "Containers/UnrealString.h"
#include "Misc/Optional.h"
#include "Provenance/Actions/BuiltInActionArgsC2PA.h"
#include "Provenance/Data/History/Actions/RecordedActionData.h"

/**
 * The actions the C2PA specification defines, as opposed to the ones Unreal invents.
 *
 * Together in one file because they carry no data of ours: a predefined action's meaning is the specification's, so
 * there is nothing per-action to declare beyond the call that records it. An action needing a USTRUCT of its own gets
 * its own file alongside this one.
 */
namespace UE::ProvenanceC2PA::BuiltInActions
{
/**
 * Records that the asset InBuilder is building was created here, rather than derived from anything.
 *
 * c2pa.created is what the first manifest in a chain says, and a manifest may hold at most one of it or of c2pa.opened -
 * so this belongs to a store being started and can never be added to one later. It is also the only action besides
 * c2pa.placed that the specification sanctions naming ingredients, which is how an input consumed in producing the asset
 * gets tied to the act that consumed it.
 *
 * @param InSourceType How the asset came to be. Always stated, where a placement states one only when a model was
 * involved: the specification makes the field a `shall` on this action in particular.
 * @param InArgs Its IngredientIds are only meaningful for a generative creation - nothing else has inputs that went in
 * without ending up in the result.
 * @return Whether the action was recorded. The reason for a failure is already logged.
 */
bool AddCreatedAction(
	C2paFFI::FC2paBuilder& InBuilder,
	const FRecordedActionData& InActionData,
	EDigitalSourceTypeC2PA InSourceType,
	const FBuiltInActionArgs& InArgs = {}
	);

/**
 * Records that the asset InBuilder is building continues the version InParentIngredientId names.
 *
 * Section 18.16.3 makes this obligatory: adding a parentOf ingredient, a c2pa.opened **shall** be added. It used to be
 * generated for us by the Edit intent, and is written by hand now that no intent is set - nothing else generates it with
 * the auto-action settings off, and **no validator catches its absence**, so leaving it out would be silent.
 *
 * States nothing about how the work was performed: opening a version is not authorship and not generative. Carries no
 * caller data either, because opening is not something a caller records - it follows from there being a parent.
 *
 * @param InParentIngredientId The parent ingredient's label, which must already have been added to InBuilder.
 * @return Whether the action was recorded. The reason for a failure is already logged.
 */
bool AddOpenedAction(C2paFFI::FC2paBuilder& InBuilder, FStringView InParentIngredientId);

/**
 * Records that the user edited the asset InBuilder is building, describing what they did.
 *
 * c2pa.edited is the spec's general action for an edit that changes the editorial meaning of the content and that no more
 * specific action covers. The spec defines no parameter of its own for it, so everything said about the edit is either
 * one of the fields any action may carry or a parameter of ours. @see ActionMetaData.
 *
 * @param InSourceType How the work was performed, whether by a person, an algorithm or a model.
 * @param InArgs Its IngredientIds are the inputs the edit consumed, such as the prompt that drove a generative pass.
 *
 * **Naming an ingredient here is an extension of ours.** The specification sanctions the field on c2pa.created and
 * requires it on three other actions; c2pa.edited is not among them, and no validator checks what is written here, so a
 * wrong reference fails nothing and is ours alone to get right. It is done anyway because the alternative is worse: a
 * generative edit cannot use c2pa.created, an input obliges no action of its own, and the other channel an action has for
 * referencing things is forbidden from naming ingredients - so this is the only place a prompt can be tied to the act that
 * consumed it. @see the README for the argument in full, and for what it costs.
 * @return Whether the action was recorded. The reason for a failure is already logged.
 */
bool AddEditedAction(
	C2paFFI::FC2paBuilder& InBuilder,
	const FRecordedActionData& InActionData,
	EDigitalSourceTypeC2PA InSourceType,
	const FBuiltInActionArgs& InArgs = {}
	);

/**
 * Records that the content the asset InBuilder is building holds is in a format other than the one it was in before.
 *
 * Both legs of an asset's life need it: importing converts a file into Unreal's own representation, and exporting converts
 * that back out again. An asset imported and then exported really did change format twice, so the manifest says so twice.
 *
 * c2pa.converted is the spec's general answer for a format change. c2pa.transcoded and c2pa.repackaged are preferred
 * where they apply, but they distinguish re-encoding the content from re-containing it unchanged, and which of the two
 * an Unreal export performs depends on the asset type.
 *
 * Says only that the format differs. It makes no claim that the content survived unaltered, which is what a manifest
 * carrying nothing but conversions would otherwise be read as saying. States nothing about how the work was performed
 * either: a format change is neither generative nor authorship.
 *
 * @return Whether the action was recorded. The reason for a failure is already logged.
 */
bool AddConvertedAction(C2paFFI::FC2paBuilder& InBuilder);

/**
 * Records that the ingredients InArgs.IngredientIds names were placed into the asset InBuilder is building.
 *
 * The ingredients alone say the asset is composed of them, but not what was done with them; the action is what ties them
 * to the edit that brought them in. c2pa.placed is one of the actions the spec requires to name the ingredients it acts
 * on, and one of the few places a validator checks an ingredient reference at all - each has to resolve to an ingredient
 * of this manifest recorded as componentOf.
 *
 * One action for however many ids are given, because what is recorded is a single act of placing.
 *
 * @param InSourceType Who or what did the placing, or unset to state nothing - which is the right answer for a placement
 * a person performed, since the field says a model was involved. Note it describes **this placement**: restating an
 * ingredient's own AI-ness here would claim our work was generative when it was not.
 * @param InArgs Its IngredientIds must each name an ingredient already added to InBuilder. Signing resolves them into
 * those ingredients' JUMBF URIs, so they never reach the signed manifest, and an id matching no ingredient fails the
 * signature rather than being dropped.
 * @return Whether the action was recorded. The reason for a failure is already logged.
 */
bool AddPlacedAction(
	C2paFFI::FC2paBuilder& InBuilder,
	const FRecordedActionData& InActionData,
	TOptional<EDigitalSourceTypeC2PA> InSourceType,
	const FBuiltInActionArgs& InArgs = {}
	);
}

#endif // WITH_C2PA
