// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"

/**
 * Every key, label, and prefix string this plugin reads or writes into a C2PA manifest or the library that builds one.
 *
 * Split by who defines the value rather than by what it is attached to, because that is what decides whether a call
 * site may change it: Standard is the specification's, Library is the c2pa-rs SDK's own API and neither is ours to
 * rename; Unreal is ours, and changing one is a compatibility decision about manifests already written rather than a
 * refactor.
 */
namespace UE::ProvenanceC2PA::Keys
{
/** Names, labels and values the C2PA specification itself defines. */
namespace Standard
{
	/** The predefined action names the specification defines that this plugin records. */
	namespace Actions
	{
		constexpr const TCHAR* CreatedActionName = TEXT("c2pa.created");
		constexpr const TCHAR* OpenedActionName = TEXT("c2pa.opened");
		constexpr const TCHAR* PlacedActionName = TEXT("c2pa.placed");
		constexpr const TCHAR* EditedActionName = TEXT("c2pa.edited");
		constexpr const TCHAR* ConvertedActionName = TEXT("c2pa.converted");
	}

	/** Assertion labels and vocabulary terms the specification defines. */
	namespace Assertions
	{
		/**
		 * The start of the label of the assertion actions live in.
		 *
		 * Only the start, because the label also carries the assertion version - c2pa.actions.v2, where the library puts
		 * them, with no suffix meaning the first version - and, where a manifest holds more than one, an __N suffix too.
		 */
		constexpr const TCHAR* ActionsLabelPrefix = TEXT("c2pa.actions");

		/**
		 * The label the specification gives the AI transparency assertion.
		 *
		 * A manifest may hold several, one per model disclosed, under the standard's __N convention for repeats, so the
		 * label of a particular one is only known once it has been written. This base label is what has to be named in
		 * Keys::Library::SettingsPaths::CreatedAssertionLabelsSettingPath, which matches on the base rather than a numbered
		 * repeat.
		 */
		constexpr const TCHAR* AiDisclosureLabel = TEXT("c2pa.ai-disclosure");

		/**
		 * The label the library gives the claim thumbnail once it turns the definition's `thumbnail` into an assertion.
		 *
		 * Written nowhere: the definition names a thumbnail in a field of its own and the library turns that into this
		 * assertion while it builds the claim, so this label only ever comes back out of a signed manifest.
		 */
		constexpr const TCHAR* ClaimThumbnailLabel = TEXT("c2pa.thumbnail.claim");

		/**
		 * What the specification requires every AI disclosure to state about the kind of model, and the value meaning
		 * "some other kind".
		 *
		 * The field is a `shall`, drawn from the specification's own table of model types, and none of those describe a
		 * model - they name the framework it was built with. Unreal does not know that, so the generic entry is what gets
		 * written: "AI/ML model which is not described by any other model type".
		 */
		constexpr const TCHAR* GenericModelType = TEXT("c2pa.types.model");

		/** The standard's own term for a prompt, which is what separates one from the other things fed to a model. */
		constexpr const TCHAR* PromptDataType = TEXT("c2pa.types.generator.prompt");

		/**
		 * The label of an assertion pointing at data held outside the manifest, together with the data's hash.
		 *
		 * One per sensitive value. Repeats follow the __N convention, so this base label is what has to be named in
		 * Keys::Library::SettingsPaths::CreatedAssertionLabelsSettingPath.
		 */
		constexpr const TCHAR* ExternalReferenceLabel = TEXT("c2pa.external-reference");

		/** The hash algorithm an external reference states. */
		constexpr const TCHAR* Sha256Algorithm = TEXT("sha256");
	}

	/** Ingredient relationship values the specification defines. */
	namespace Ingredients
	{
		/**
		 * How an ingredient says it is the version the manifest carrying it was built from, rather than something merely
		 * used by it. The one relationship that makes an ingredient part of the asset's own history.
		 */
		constexpr const TCHAR* ParentRelationship = TEXT("parentOf");
	}

	/**
	 * The MIME type a bare manifest store is read, written, and composed under, having no asset around it.
	 *
	 * @see AssetProvenance::FManifestStoreSourceC2PA, which is what a store has to be described as before anything will
	 * read it back.
	 */
	constexpr const TCHAR* ManifestStoreMimeType = TEXT("application/c2pa");

	/** The extension of a manifest store kept beside its content rather than inside it. Without the leading dot. */
	constexpr const TCHAR* SidecarFileExtension = TEXT("c2pa");
}

/** Strings the c2pa-rs library's own API defines - its settings schema and status codes - rather than the specification. */
namespace Library
{
	/**
	 * Paths into the library's C2paSettings, which cbindgen's c2pa.h asks for by name without declaring, so getting one
	 * wrong is rejected outright rather than ignored.
	 */
	namespace SettingsPaths
	{
		/**
		 * Turns on the working store support that c2pa_builder_to_archive and c2pa_builder_write_ingredient_archive need.
		 */
		constexpr const char* GenerateArchiveSettingPath = "builder.generate_c2pa_archive";

		/** Verifying a working store archive on read fails the read: it is bound to an empty asset and signed with a placeholder certificate. */
		constexpr const char* VerifyAfterReadingSettingPath = "verify.verify_after_reading";

		/** On by default since c2pa-rs 0.91.0. @see FContextSettings::bVerifyAfterSign */
		constexpr const char* VerifyAfterSignSettingPath = "verify.verify_after_sign";

		/**
		 * Says which assertions the signer is making rather than merely gathering, so they land in the claim's
		 * created_assertions and are attributed to whoever signed it.
		 *
		 * Needed because restoring a working store re-adds every assertion as gathered, whatever the store said, so an
		 * assertion of ours would otherwise arrive at the signature disowned. Set on every context rather than only the
		 * signing ones: it is read when a claim is built and means nothing to a context that only reads.
		 */
		constexpr const char* CreatedAssertionLabelsSettingPath = "builder.created_assertion_labels";

		/** On by default, but nothing is trusted unless trust anchors are given. @see FContextSettings::bVerifyTrust */
		constexpr const char* VerifyTrustSettingPath = "verify.verify_trust";
	}

	/**
	 * The JSON the trust anchors are handed to the library as, through c2pa_settings_update_from_string.
	 *
	 * trust.anchors is a list of objects, which c2pa_settings_set_value rejects. The older trust.trust_anchors string
	 * is accepted by c2pa_settings_set_value but ignored when a manifest is read.
	 */
	namespace TrustSettings
	{
		constexpr const char* SettingsFormat = "json";

		constexpr const TCHAR* TrustKey = TEXT("trust");
		constexpr const TCHAR* AnchorsKey = TEXT("anchors");

		/** The PEM bundle of one anchor. */
		constexpr const TCHAR* TrustAnchorsKey = TEXT("trust_anchors");

		/** Names where an anchor came from. Reported back as trustListUri when a signer is trusted. */
		constexpr const TCHAR* TrustUriKey = TEXT("trust_uri");

		/** Required on every anchor. */
		constexpr const TCHAR* TrustKindKey = TEXT("trust_kind");

		/** The kind of anchor that vouches for manifest signers, as against timestamp authorities. */
		constexpr const TCHAR* ManifestTrustKind = TEXT("manifest");
	}

	/** Status codes the library reports, out of the specification's own table of validation status codes. */
	namespace StatusCodes
	{
		/** What the library calls a content hash matching the DataHash assertion that binds it. */
		constexpr const TCHAR* DataHashMatchCode = TEXT("assertion.dataHash.match");

		/**
		 * Reported when the content does not hash to what the DataHash recorded, and since c2pa-rs 0.91.0 also when an
		 * exclusion does not match where the library located the manifest, or the library could not locate it. Both cases
		 * have the same explanation. @see ManifestVerificationUtils::RemoveManifestLocationMismatch
		 */
		constexpr const TCHAR* DataHashMismatchCode = TEXT("assertion.dataHash.mismatch");
	}
}

/** Keys, labels and prefixes Unreal invented; nothing here is defined by the specification. */
namespace Unreal
{
	/** Custom action names this plugin defines, for something the specification has no predefined action for. */
	namespace Actions
	{
		/**
		 * Records that an Unreal asset is no longer at the path its manifest says it is.
		 *
		 * Section 18.15.1 provides for "entity-specific action name (com.fabrikam.gaussianBlur, etc.)", constrained only by
		 * the regexp in 18.15.12, which is looser than the rule for assertion labels. This conforms to the stricter one
		 * anyway, which is always safe.
		 */
		constexpr const TCHAR* AssetPathChangedActionName = TEXT("com.epicgames.unreal.assetPathChanged");

		/**
		 * Records that the build recording into a manifest is no longer the one that recorded what came before.
		 *
		 * Deliberately not spelt after the specification's c2pa.version_updated, which 18.15.11 deprecates, and which meant
		 * a new version of the asset rather than of the software. The assertion says which build is recording now; these
		 * mark where in the run of actions the answer changed.
		 */
		constexpr const TCHAR* EngineVersionChangedActionName = TEXT("com.epicgames.unreal.engineVersionChanged");
	}

	/** Custom assertions this plugin defines, and the fields they carry. */
	namespace Assertions
	{
		/**
		 * Says which Unreal asset the manifest is about.
		 *
		 * An assertion rather than an action because it states something true of the content rather than something that
		 * happened to it. Named in Keys::Library::SettingsPaths::CreatedAssertionLabelsSettingPath, because the library
		 * treats an assertion written into a definition as gathered unless told otherwise, and only created assertions are
		 * attributed to the signer.
		 */
		constexpr const TCHAR* AssetInfoLabel = TEXT("com.epicgames.unreal.asset");

		/**
		 * Says which engine build a manifest was recorded by, and which shape the Unreal data in it is written in.
		 *
		 * One per manifest, stating the build that recorded last. The claim_generator_info names an engine too, but as one
		 * version string that a reader has to pull apart to get at the changelist, and the library adds an entry of its own
		 * beside it. This states each value on its own. @see Keys::Unreal::Actions::EngineVersionChangedActionName for
		 * where the builds before it are recorded.
		 */
		constexpr const TCHAR* EngineLabel = TEXT("com.epicgames.unreal.engine");

		/**
		 * The field an Unreal assertion puts its reflected data in, as text.
		 *
		 * Not namespaced, because the assertion's own label already is. An action carrying the same kind of data needs a
		 * reverse-domain key instead, since action parameters share a map with keys the specification owns. @see
		 * Keys::Unreal::CustomData::DataParameter.
		 */
		constexpr const TCHAR* StructTextField = TEXT("structText");

		/**
		 * Holds what a storage service needs to find the sensitive values the manifest's external references point at.
		 *
		 * Present only in a manifest with at least one external reference. Named in
		 * Keys::Library::SettingsPaths::CreatedAssertionLabelsSettingPath.
		 */
		constexpr const TCHAR* SensitiveDataLabel = TEXT("com.epicgames.unreal.sensitiveData");

		/** The field of the sensitive data assertion saying which shape the rest of it is in. */
		constexpr const TCHAR* SensitiveDataFormatVersionField = TEXT("formatVersion");

		/** The field of the sensitive data assertion holding the signer's context data, as struct text. */
		constexpr const TCHAR* SensitiveContextDataField = TEXT("contextData");

		/** The shape the sensitive data assertion is written in. */
		constexpr int32 SensitiveDataFormatVersion = 1;
	}

	/**
	 * Keys under which actions and ingredients carry data that is ours rather than the specification's.
	 *
	 * Shared between actions and ingredients because the two differ only in which object the keys hang off and what that
	 * object is called - an action's `parameters`, an ingredient's `metadata` - while what a caller may attach, how it is
	 * stamped and how it reads back are the same in both. Both places are also the only place on their owner where a key
	 * the library does not recognise survives to a signature; anything written beside them is dropped in silence.
	 */
	namespace CustomData
	{
		/**
		 * Where the tags Unreal attached go, as an array of strings.
		 *
		 * The standard has no notion of a tag, so this is ours in full. Namespaced because section 18.15.4.7 requires it of
		 * every custom parameter, and `internal` because nothing outside Unreal is meant to read them.
		 */
		constexpr const TCHAR* TagsKey = TEXT("com.epicgames.unreal.internal.tags");

		/**
		 * Prefix of the key holding one entry of a caller's own data; the entry's identifier completes it.
		 *
		 * One key per entry rather than one object holding all of them, so that a viewer showing raw data shows which tool
		 * said what. Distinct from DataParameter, which is where an Unreal action of fixed shape puts its own payload, so
		 * reading one never picks up the other.
		 */
		constexpr const TCHAR* CustomDataKeyPrefix = TEXT("com.epicgames.unreal.custom.");

		/**
		 * Where the label of the AI disclosure assertion describing this action goes, as a string.
		 *
		 * A key of ours standing in for parameters.relatedAssertions, which is what the specification defines for an action
		 * to reference an assertion by and which **cannot be written**. That field takes a hash of the assertion it names;
		 * the hash covers a random salt the library generates afresh on every claim build, so no value written here would
		 * still be correct by the time the claim is signed. A label survives that, at the cost of only Unreal knowing to
		 * follow it. `internal` for the same reason as the tags: nothing outside Unreal is meant to read it.
		 */
		constexpr const TCHAR* AiDisclosureKey = TEXT("com.epicgames.unreal.internal.aiDisclosure");

		/**
		 * The parameter key an Unreal action puts its reflected data under.
		 *
		 * Namespaced because the specification requires it of custom parameters - section 18.15.4.7: "Custom fields shall
		 * conform to the same syntax as entity-specific namespacing, e.g. com.litware.someFieldName." One key for every
		 * action rather than one per action: the action's own name says which struct the text belongs to, so a single
		 * decoder serves all of them. @see StructPayloadUtils.
		 */
		constexpr const TCHAR* DataParameter = TEXT("com.epicgames.unreal.data");

		/**
		 * Where an ingredient carries the identifier the caller gave it.
		 *
		 * The name as the caller wrote it, where the ingredient's own `label` carries Ingredients::CallerLabelPrefix in
		 * front of it. The label is a field of a live builder and does not survive into a signed manifest, where the
		 * library replaces it with the assertion label. Metadata is carried through untouched, so this is how a signed
		 * manifest can still be asked which ingredient a caller meant, and the reason the prefix stays a build-time detail
		 * nothing outside sees. Namespaced because section 18.3.2 requires it of custom metadata, and `internal` because
		 * nothing outside Unreal is meant to read it.
		 */
		constexpr const TCHAR* IdMetaDataKey = TEXT("com.epicgames.unreal.internal.ingredientId");

		/**
		 * Where an action or an ingredient lists the labels of the external references holding its sensitive values, as an
		 * array of strings. A prompt ingredient lists its prompt's reference.
		 *
		 * A stand-in for parameters.relatedAssertions, which cannot be written. @see AiDisclosureKey.
		 */
		constexpr const TCHAR* SensitiveDataLinkKey = TEXT("com.epicgames.unreal.internal.sensitiveData");

		/** Where the metadata of an external reference holding custom data names the identifier it was recorded under. */
		constexpr const TCHAR* CustomDataIdMetaDataKey = TEXT("com.epicgames.unreal.customDataId");
	}

	/** How an external reference describes the sensitive value it points at. */
	namespace Sensitive
	{
		/** The data type of an external reference holding custom data. One holding a prompt states Standard::Assertions::PromptDataType. */
		constexpr const TCHAR* CustomDataType = TEXT("com.epicgames.unreal.types.customData");

		/** The `dc:format` of every external reference to a sensitive value. */
		constexpr const TCHAR* RecordFormat = TEXT("application/vnd.epicgames.unreal.sensitive-record");
	}

	/** Conventions this plugin invented for naming and formatting ingredients, with nothing behind them in the specification. */
	namespace Ingredients
	{
		/**
		 * What an identifier starts with when the caller gave none and we had to name the ingredient ourselves.
		 *
		 * A prefix rather than a bare GUID because an identifier is the ingredient's `label`, and a label has to start with
		 * a letter where a GUID's digits need not. It also says in the manifest itself that nobody chose this name, so
		 * nothing later mistakes it for something an action was meant to be able to point at.
		 */
		constexpr const TCHAR* UnnamedIdPrefix = TEXT("unnamed_");

		/**
		 * What a caller's own identifier is prefixed with to make it the ingredient's `label`.
		 *
		 * The label is the builder's key, and the names generated here - the parent and each prompt - share that key space
		 * with whatever a caller chose. Prefixing the caller's side puts the two in separate spaces, so no name a caller
		 * picks can reach an ingredient this plugin declared. The alternative, forbidding the names we happen to generate,
		 * would have to grow every time a new one is added.
		 *
		 * Only the label carries it. The identifier mirror keeps the caller's name as they wrote it, which is what a
		 * manifest read back reports, so nothing outside sees the prefix. Nor does a signed manifest: the library replaces
		 * the label with the assertion label at claim build, and deletes `ingredientIds` outright.
		 */
		constexpr const TCHAR* CallerLabelPrefix = TEXT("com.epicgames.unreal.ingredient.");

		/**
		 * The parent ingredient's label, which no caller can collide with because theirs carry CallerLabelPrefix.
		 *
		 * Fixed rather than generated, so the label baked into an archive at capture time is the one the manifest names at
		 * build time. The JSON supplied when the archive is added back would override a differing one, and did.
		 */
		constexpr const TCHAR* ParentLabel = TEXT("parent");

		/**
		 * Where the prompt's own bytes are registered as a builder resource, before an ingredient is pointed at them.
		 *
		 * A prefix rather than a fixed identifier because c2pa_builder_add_resource refuses one the builder already holds,
		 * so each prompt needs an identifier of its own.
		 */
		constexpr const TCHAR* PromptResourceIdPrefix = TEXT("prompt_");

		/** What a prompt ingredient states its content is, and what the embedded data assertion holding it is labelled with. */
		constexpr const TCHAR* PromptFormat = TEXT("text/plain");
	}

	/**
	 * How Unreal names itself in a manifest's claim_generator_info.
	 *
	 * Read as well as written: the library adds a claim generator entry of its own to every manifest it builds, so
	 * finding out which engine built one means looking for this name rather than taking the first entry.
	 */
	constexpr const TCHAR* ClaimGeneratorName = TEXT("Unreal Engine");

	/** Names the claim thumbnail among the builder's resources, for the definition to point at. */
	constexpr const TCHAR* ThumbnailResourceId = TEXT("thumbnail");
}
}
