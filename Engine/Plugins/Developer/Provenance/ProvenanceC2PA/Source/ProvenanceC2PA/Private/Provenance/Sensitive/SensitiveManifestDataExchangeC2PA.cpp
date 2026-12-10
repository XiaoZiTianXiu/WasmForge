// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Provenance/Sensitive/SensitiveManifestDataExchangeC2PA.h"

#include "C2pa/KeyConstantsC2PA.h"
#include "Containers/Set.h"
#include "Containers/StringView.h"
#include "LogProvenanceC2PA.h"
#include "Misc/Optional.h"
#include "Provenance/Data/Generic/AI/Prompt.h"
#include "Provenance/Data/Sensitive/RawInstancedStruct.h"
#include "Provenance/Payload/ActionCustomDataUtils.h"
#include "Provenance/Sensitive/SensitiveHashUtilsC2PA.h"
#include "Templates/UnrealTemplate.h"

#if WITH_C2PA
#include "Dom/JsonObject.h"
#include "Provenance/Sensitive/SensitiveReferenceJsonUtilsC2PA.h"
#endif // WITH_C2PA

namespace UE::ProvenanceC2PA::SensitiveManifestDataExchangeDetail
{
static AssetProvenance::ESensitiveDataValidationCode Validate(
	const TMap<AssetProvenance::Sensitivity::FSensitiveURL, FSensitiveReferenceC2PA>& InReferences,
	const AssetProvenance::Sensitivity::FSensitiveURL& InUrl,
	ESensitiveItemKindC2PA InKind,
	TConstArrayView<uint8> InPayload,
	const AssetProvenance::Sensitivity::FSalt& InSalt
	)
{
	const FSensitiveReferenceC2PA* const Reference = InReferences.Find(InUrl);
	if (!Reference || Reference->Kind != InKind)
	{
		return AssetProvenance::ESensitiveDataValidationCode::UnknownUrl;
	}

	if (!Reference->Algorithm.Equals(Keys::Standard::Assertions::Sha256Algorithm, ESearchCase::CaseSensitive))
	{
		return AssetProvenance::ESensitiveDataValidationCode::UnsupportedAlgorithm;
	}

	const TUniquePtr<FEncryptionContext> CryptoContext = SensitiveHashUtils::CreateContext();
	const TOptional<TArray<uint8>> Hash = CryptoContext ? SensitiveHashUtils::Hash(*CryptoContext, InSalt, InPayload) : TOptional<TArray<uint8>>();
	return Hash && *Hash == Reference->Hash
		? AssetProvenance::ESensitiveDataValidationCode::Valid
		: AssetProvenance::ESensitiveDataValidationCode::HashMismatch;
}

#if WITH_C2PA
/** @return InReferences keyed by URL, without the URLs that more than one of them uses. */
static TMap<AssetProvenance::Sensitivity::FSensitiveURL, FSensitiveReferenceC2PA> MapByUrl(TArray<FSensitiveReferenceC2PA> InReferences)
{
	using AssetProvenance::Sensitivity::FSensitiveURL;

	TMap<FSensitiveURL, FSensitiveReferenceC2PA> ByUrl;
	TSet<FSensitiveURL> Repeated;
	for (FSensitiveReferenceC2PA& Reference : InReferences)
	{
		const FSensitiveURL Url = Reference.Url;
		if (ByUrl.Contains(Url))
		{
			Repeated.Add(Url);
			continue;
		}

		ByUrl.Add(Url, MoveTemp(Reference));
	}

	if (Repeated.IsEmpty())
	{
		return ByUrl;
	}

	UE_LOGF(LogProvenanceC2PA, Warning,
		"%d URLs are each referenced more than once by the sensitive data of this manifest, so the values they point at cannot be checked.",
		Repeated.Num()
		);
	for (const FSensitiveURL& Url : Repeated)
	{
		ByUrl.Remove(Url);
	}

	return ByUrl;
}
#endif // WITH_C2PA
}

namespace UE::ProvenanceC2PA
{
FSensitiveManifestDataExchangeC2PA::FSensitiveManifestDataExchangeC2PA(const FJsonObject& InManifest)
{
#if WITH_C2PA
	References = SensitiveManifestDataExchangeDetail::MapByUrl(SensitiveReferenceJsonUtils::ReadReferences(InManifest));

	if (!References.IsEmpty())
	{
		ContextData = SensitiveReferenceJsonUtils::ReadContextData(InManifest);
	}
#endif // WITH_C2PA
}

bool FSensitiveManifestDataExchangeC2PA::HasSensitiveData() const
{
	return !References.IsEmpty();
}

FInstancedStruct FSensitiveManifestDataExchangeC2PA::GetSensitiveContextData() const
{
	return ContextData;
}

AssetProvenance::ESensitiveDataValidationCode FSensitiveManifestDataExchangeC2PA::ValidatePrompt(
	const AssetProvenance::Sensitivity::FSensitiveURL& InUrl,
	const AssetProvenance::FPrompt& InPrompt,
	const AssetProvenance::Sensitivity::FSalt& InSalt
	) const
{
	const TArray<uint8> Payload = SensitiveHashUtils::MakePayload(InPrompt.Text);
	return SensitiveManifestDataExchangeDetail::Validate(References, InUrl, ESensitiveItemKindC2PA::Prompt, Payload, InSalt);
}

AssetProvenance::ESensitiveDataValidationCode FSensitiveManifestDataExchangeC2PA::ValidateCustomData(
	const AssetProvenance::Sensitivity::FSensitiveURL& InUrl,
	const AssetProvenance::FRawInstancedStruct& InData,
	const AssetProvenance::Sensitivity::FSalt& InSalt
	) const
{
	return SensitiveManifestDataExchangeDetail::Validate(References, InUrl, ESensitiveItemKindC2PA::CustomData, InData.Payload, InSalt);
}

FInstancedStruct FSensitiveManifestDataExchangeC2PA::ParseCustomData(
	const AssetProvenance::Sensitivity::FSensitiveURL& InUrl, const AssetProvenance::FRawInstancedStruct& InData
	) const
{
	const FSensitiveReferenceC2PA* const Reference = References.Find(InUrl);
	if (!Reference || Reference->Kind != ESensitiveItemKindC2PA::CustomData)
	{
		return FInstancedStruct();
	}

	const FString Text = FString::ConstructFromPtrSize(reinterpret_cast<const UTF8CHAR*>(InData.Payload.GetData()), InData.Payload.Num());
	TOptional<FInstancedStruct> Data = ActionCustomData::FromPayloadText(Text, Reference->CustomDataId);
	return Data ? MoveTemp(*Data) : FInstancedStruct();
}
}
