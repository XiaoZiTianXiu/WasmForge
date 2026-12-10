// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Provenance/Utils/ErrorCodeUtils.h"

#include "Misc/AssertionMacros.h"
#include "Provenance/Errors/CaptureAsIngredientError.h"
#include "Provenance/Errors/CaptureAsIngredientUnrealAssetError.h"
#include "Provenance/Errors/SensitiveProvenanceRetrievalError.h"
#include "Provenance/Errors/SignAndEmbedError.h"
#include "Provenance/Errors/SignAndEmbedUnrealAssetError.h"
#include "Provenance/Errors/SignToSidecarError.h"
#include "Provenance/Errors/SignToSidecarUnrealAssetError.h"
#include "Provenance/Errors/SignUnrealAssetError.h"
#include "Provenance/Sensitive/ESensitiveSigningError.h"
#include "Sensitivity/Errors/SensitiveDataRetrievalError.h"

namespace UE::AssetProvenance::ErrorCodeUtils
{
ECaptureAsIngredientUnrealAssetErrorCode ToCaptureAsIngredientUnrealAssetErrorCode(ECaptureAsIngredientErrorCode InErrorCode)
{
	static_assert(static_cast<int32>(ECaptureAsIngredientErrorCode::Count) == 2, "ECaptureAsIngredientErrorCode gained a value; handle it below.");
	switch (InErrorCode)
	{
	case ECaptureAsIngredientErrorCode::NeedsManifest:
		return ECaptureAsIngredientUnrealAssetErrorCode::NeedsManifest;
	case ECaptureAsIngredientErrorCode::GenericError:
		return ECaptureAsIngredientUnrealAssetErrorCode::GenericError;
	default:
		checkNoEntry();
		return ECaptureAsIngredientUnrealAssetErrorCode::GenericError;
	}
}

ECaptureAsIngredientUnrealAssetErrorCode ToCaptureAsIngredientUnrealAssetErrorCode(ESignUnrealAssetErrorCode InErrorCode)
{
	static_assert(static_cast<int32>(ESignUnrealAssetErrorCode::Count) == 12, "ESignUnrealAssetErrorCode gained a value; handle it below.");
	switch (InErrorCode)
	{
	case ESignUnrealAssetErrorCode::SensitiveDataNotStorable:
		return ECaptureAsIngredientUnrealAssetErrorCode::SensitiveDataNotStorable;
	case ESignUnrealAssetErrorCode::SensitiveDataServiceNotRegistered:
		return ECaptureAsIngredientUnrealAssetErrorCode::SensitiveDataServiceNotRegistered;
	case ESignUnrealAssetErrorCode::SensitiveDataStoreFailed:
		return ECaptureAsIngredientUnrealAssetErrorCode::SensitiveDataStoreFailed;
	case ESignUnrealAssetErrorCode::SensitiveDataStale:
		return ECaptureAsIngredientUnrealAssetErrorCode::SensitiveDataStale;
	case ESignUnrealAssetErrorCode::SensitiveDataRecordMissing:
		return ECaptureAsIngredientUnrealAssetErrorCode::SensitiveDataRecordMissing;
	case ESignUnrealAssetErrorCode::NoProvenance:
	case ESignUnrealAssetErrorCode::NothingToSign:
	case ESignUnrealAssetErrorCode::SigningNotConfigured:
	case ESignUnrealAssetErrorCode::IoError:
	case ESignUnrealAssetErrorCode::SourceControlRefused:
	case ESignUnrealAssetErrorCode::GenericError:
	case ESignUnrealAssetErrorCode::Stale:
		// GenericError rather than NeedsManifest: there is a manifest, and signing it is what went wrong.
		return ECaptureAsIngredientUnrealAssetErrorCode::GenericError;
	default:
		checkNoEntry();
		return ECaptureAsIngredientUnrealAssetErrorCode::GenericError;
	}
}

ESignAndEmbedUnrealAssetErrorCode ToSignAndEmbedUnrealAssetErrorCode(ESignAndEmbedErrorCode InErrorCode)
{
	static_assert(static_cast<int32>(ESignAndEmbedErrorCode::Count) == 9, "ESignAndEmbedErrorCode gained a value; handle it below.");
	switch (InErrorCode)
	{
	case ESignAndEmbedErrorCode::NoProvenance:
		return ESignAndEmbedUnrealAssetErrorCode::NoProvenance;
	case ESignAndEmbedErrorCode::NothingToSign:
		return ESignAndEmbedUnrealAssetErrorCode::NothingToSign;
	case ESignAndEmbedErrorCode::SigningNotConfigured:
		return ESignAndEmbedUnrealAssetErrorCode::SigningNotConfigured;
	case ESignAndEmbedErrorCode::IoError:
		return ESignAndEmbedUnrealAssetErrorCode::IoError;
	case ESignAndEmbedErrorCode::SourceControlRefused:
		return ESignAndEmbedUnrealAssetErrorCode::SourceControlRefused;
	case ESignAndEmbedErrorCode::SensitiveDataNotStorable:
		return ESignAndEmbedUnrealAssetErrorCode::SensitiveDataNotStorable;
	case ESignAndEmbedErrorCode::SensitiveDataStale:
		return ESignAndEmbedUnrealAssetErrorCode::SensitiveDataStale;
	case ESignAndEmbedErrorCode::SensitiveDataRecordMissing:
		return ESignAndEmbedUnrealAssetErrorCode::SensitiveDataRecordMissing;
	case ESignAndEmbedErrorCode::GenericError:
		return ESignAndEmbedUnrealAssetErrorCode::GenericError;
	default:
		checkNoEntry();
		return ESignAndEmbedUnrealAssetErrorCode::GenericError;
	}
}

ESignToSidecarUnrealAssetErrorCode ToSignToSidecarUnrealAssetErrorCode(ESignToSidecarErrorCode InErrorCode)
{
	static_assert(static_cast<int32>(ESignToSidecarErrorCode::Count) == 7, "ESignToSidecarErrorCode gained a value; handle it below.");
	switch (InErrorCode)
	{
	case ESignToSidecarErrorCode::NoProvenance:
		return ESignToSidecarUnrealAssetErrorCode::NoProvenance;
	case ESignToSidecarErrorCode::SigningNotConfigured:
		return ESignToSidecarUnrealAssetErrorCode::SigningNotConfigured;
	case ESignToSidecarErrorCode::IoError:
		return ESignToSidecarUnrealAssetErrorCode::IoError;
	case ESignToSidecarErrorCode::SensitiveDataNotStorable:
		return ESignToSidecarUnrealAssetErrorCode::SensitiveDataNotStorable;
	case ESignToSidecarErrorCode::SensitiveDataStale:
		return ESignToSidecarUnrealAssetErrorCode::SensitiveDataStale;
	case ESignToSidecarErrorCode::SensitiveDataRecordMissing:
		return ESignToSidecarUnrealAssetErrorCode::SensitiveDataRecordMissing;
	case ESignToSidecarErrorCode::GenericError:
		return ESignToSidecarUnrealAssetErrorCode::GenericError;
	default:
		checkNoEntry();
		return ESignToSidecarUnrealAssetErrorCode::GenericError;
	}
}

ESignUnrealAssetErrorCode ToSignUnrealAssetErrorCode(ESignAndEmbedErrorCode InErrorCode)
{
	static_assert(static_cast<int32>(ESignAndEmbedErrorCode::Count) == 9, "ESignAndEmbedErrorCode gained a value; handle it below.");
	switch (InErrorCode)
	{
	case ESignAndEmbedErrorCode::NoProvenance:
		return ESignUnrealAssetErrorCode::NoProvenance;
	case ESignAndEmbedErrorCode::NothingToSign:
		return ESignUnrealAssetErrorCode::NothingToSign;
	case ESignAndEmbedErrorCode::SigningNotConfigured:
		return ESignUnrealAssetErrorCode::SigningNotConfigured;
	case ESignAndEmbedErrorCode::IoError:
		return ESignUnrealAssetErrorCode::IoError;
	case ESignAndEmbedErrorCode::SourceControlRefused:
		return ESignUnrealAssetErrorCode::SourceControlRefused;
	case ESignAndEmbedErrorCode::SensitiveDataNotStorable:
		return ESignUnrealAssetErrorCode::SensitiveDataNotStorable;
	case ESignAndEmbedErrorCode::SensitiveDataStale:
		return ESignUnrealAssetErrorCode::SensitiveDataStale;
	case ESignAndEmbedErrorCode::SensitiveDataRecordMissing:
		return ESignUnrealAssetErrorCode::SensitiveDataRecordMissing;
	case ESignAndEmbedErrorCode::GenericError:
		return ESignUnrealAssetErrorCode::GenericError;
	default:
		checkNoEntry();
		return ESignUnrealAssetErrorCode::GenericError;
	}
}

ESignAndEmbedUnrealAssetErrorCode ToSignAndEmbedUnrealAssetErrorCode(ESensitiveSigningError InError)
{
	static_assert(static_cast<int32>(ESensitiveSigningError::Count) == 4, "ESensitiveSigningError gained a value; handle it below.");
	switch (InError)
	{
	case ESensitiveSigningError::NotStorable:
		return ESignAndEmbedUnrealAssetErrorCode::SensitiveDataNotStorable;
	case ESensitiveSigningError::ServiceNotRegistered:
		return ESignAndEmbedUnrealAssetErrorCode::SensitiveDataServiceNotRegistered;
	case ESensitiveSigningError::StoreFailed:
		return ESignAndEmbedUnrealAssetErrorCode::SensitiveDataStoreFailed;
	case ESensitiveSigningError::SaltUnavailable:
		return ESignAndEmbedUnrealAssetErrorCode::GenericError;
	default:
		checkNoEntry();
		return ESignAndEmbedUnrealAssetErrorCode::GenericError;
	}
}

ESignToSidecarUnrealAssetErrorCode ToSignToSidecarUnrealAssetErrorCode(ESensitiveSigningError InError)
{
	static_assert(static_cast<int32>(ESensitiveSigningError::Count) == 4, "ESensitiveSigningError gained a value; handle it below.");
	switch (InError)
	{
	case ESensitiveSigningError::NotStorable:
		return ESignToSidecarUnrealAssetErrorCode::SensitiveDataNotStorable;
	case ESensitiveSigningError::ServiceNotRegistered:
		return ESignToSidecarUnrealAssetErrorCode::SensitiveDataServiceNotRegistered;
	case ESensitiveSigningError::StoreFailed:
		return ESignToSidecarUnrealAssetErrorCode::SensitiveDataStoreFailed;
	case ESensitiveSigningError::SaltUnavailable:
		return ESignToSidecarUnrealAssetErrorCode::GenericError;
	default:
		checkNoEntry();
		return ESignToSidecarUnrealAssetErrorCode::GenericError;
	}
}

ESignUnrealAssetErrorCode ToSignUnrealAssetErrorCode(ESensitiveSigningError InError)
{
	static_assert(static_cast<int32>(ESensitiveSigningError::Count) == 4, "ESensitiveSigningError gained a value; handle it below.");
	switch (InError)
	{
	case ESensitiveSigningError::NotStorable:
		return ESignUnrealAssetErrorCode::SensitiveDataNotStorable;
	case ESensitiveSigningError::ServiceNotRegistered:
		return ESignUnrealAssetErrorCode::SensitiveDataServiceNotRegistered;
	case ESensitiveSigningError::StoreFailed:
		return ESignUnrealAssetErrorCode::SensitiveDataStoreFailed;
	case ESensitiveSigningError::SaltUnavailable:
		return ESignUnrealAssetErrorCode::GenericError;
	default:
		checkNoEntry();
		return ESignUnrealAssetErrorCode::GenericError;
	}
}

TOptional<EUnstorableSensitiveDataOutcome> ToUnstorableSensitiveDataOutcome(ESensitiveSigningError InError)
{
	static_assert(static_cast<int32>(ESensitiveSigningError::Count) == 4, "ESensitiveSigningError gained a value; handle it below.");
	switch (InError)
	{
	case ESensitiveSigningError::NotStorable:
		return EUnstorableSensitiveDataOutcome::NotSigned;
	case ESensitiveSigningError::ServiceNotRegistered:
		return EUnstorableSensitiveDataOutcome::ServiceNotRegistered;
	case ESensitiveSigningError::StoreFailed:
		[[fallthrough]];
	case ESensitiveSigningError::SaltUnavailable:
		return {};
	default:
		checkNoEntry();
		return {};
	}
}

ESensitiveProvenanceRetrievalErrorCode ToSensitiveProvenanceRetrievalErrorCode(Sensitivity::ESensitiveDataRetrievalErrorCode InErrorCode)
{
	using Sensitivity::ESensitiveDataRetrievalErrorCode;

	static_assert(static_cast<int32>(ESensitiveDataRetrievalErrorCode::Count) == 4, "ESensitiveDataRetrievalErrorCode gained a value.");
	switch (InErrorCode)
	{
	case ESensitiveDataRetrievalErrorCode::NotFound:
		return ESensitiveProvenanceRetrievalErrorCode::NotFound;
	case ESensitiveDataRetrievalErrorCode::PermissionDenied:
		return ESensitiveProvenanceRetrievalErrorCode::PermissionDenied;
	case ESensitiveDataRetrievalErrorCode::Unavailable:
		return ESensitiveProvenanceRetrievalErrorCode::Unavailable;
	case ESensitiveDataRetrievalErrorCode::GenericError:
		return ESensitiveProvenanceRetrievalErrorCode::GenericError;
	default:
		checkNoEntry();
		return ESensitiveProvenanceRetrievalErrorCode::GenericError;
	}
}
}
