// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Provenance/Actions/DigitalSourceTypeUtilsC2PA.h"

#if WITH_C2PA

#include "Misc/AssertionMacros.h"
#include "Misc/CString.h"

namespace UE::ProvenanceC2PA::DigitalSourceTypeDetail
{
/**
 * @return The value of InVocabularyType whose source type is InSourceType, or unset if none is.
 *
 * Derived from the forward mapping rather than written out a second time, so that reading and writing cannot come to
 * disagree about what an IRI means.
 */
template<typename VocabularyType>
static TOptional<VocabularyType> FindVocabularyValue(EDigitalSourceTypeC2PA InSourceType)
{
	for (int32 Index = 0; Index < static_cast<int32>(VocabularyType::Count); ++Index)
	{
		const VocabularyType Candidate = static_cast<VocabularyType>(Index);

		// Held as an optional whichever overload answered, since the one for placements states nothing for a placement a
		// person performed and there is no IRI for that to have matched.
		const TOptional<EDigitalSourceTypeC2PA> Mapped = DigitalSourceTypeUtils::ToDigitalSourceType(Candidate);
		if (Mapped && *Mapped == InSourceType)
		{
			return Candidate;
		}
	}

	return {};
}
}

namespace UE::ProvenanceC2PA::DigitalSourceTypeUtils
{
FStringView ToIri(EDigitalSourceTypeC2PA InSourceType)
{
	static_assert(static_cast<int32>(EDigitalSourceTypeC2PA::Count) == 10,
		"EDigitalSourceTypeC2PA gained a value; give it an IRI below. Look it up rather than guessing - a wrong one is signed silently.");

	switch (InSourceType)
	{
	case EDigitalSourceTypeC2PA::DigitalCreation:
		return TEXTVIEW("http://cv.iptc.org/newscodes/digitalsourcetype/digitalCreation");
	case EDigitalSourceTypeC2PA::DigitalCapture:
		return TEXTVIEW("http://cv.iptc.org/newscodes/digitalsourcetype/digitalCapture");
	case EDigitalSourceTypeC2PA::ComputationalCapture:
		return TEXTVIEW("http://cv.iptc.org/newscodes/digitalsourcetype/computationalCapture");
	case EDigitalSourceTypeC2PA::AlgorithmicMedia:
		return TEXTVIEW("http://cv.iptc.org/newscodes/digitalsourcetype/algorithmicMedia");
	case EDigitalSourceTypeC2PA::TrainedAlgorithmicMedia:
		// trainedAlgorithmicMedia is IPTC's. C2PA has a similarly spelt trainedAlgorithmicData of its own, under a
		// different domain, which means something else entirely.
		return TEXTVIEW("http://cv.iptc.org/newscodes/digitalsourcetype/trainedAlgorithmicMedia");
	case EDigitalSourceTypeC2PA::HumanEdits:
		return TEXTVIEW("http://cv.iptc.org/newscodes/digitalsourcetype/humanEdits");
	case EDigitalSourceTypeC2PA::AlgorithmicallyEnhanced:
		return TEXTVIEW("http://cv.iptc.org/newscodes/digitalsourcetype/algorithmicallyEnhanced");
	case EDigitalSourceTypeC2PA::CompositeWithTrainedAlgorithmicMedia:
		// compositeWith, not compositedWith, however often the latter is written.
		return TEXTVIEW("http://cv.iptc.org/newscodes/digitalsourcetype/compositeWithTrainedAlgorithmicMedia");
	case EDigitalSourceTypeC2PA::CompositeSynthetic:
		return TEXTVIEW("http://cv.iptc.org/newscodes/digitalsourcetype/compositeSynthetic");
	case EDigitalSourceTypeC2PA::Other:
		// Reached only when reading: nothing a caller can record maps here, and there is no IRI to give back.
		return FStringView();
	default: checkNoEntry(); return FStringView();
	}
}

EDigitalSourceTypeC2PA ToDigitalSourceType(AssetProvenance::ECreationSourceType InSourceType)
{
	static_assert(static_cast<int32>(AssetProvenance::ECreationSourceType::Count) == 4,
		"ECreationSourceType gained a value; say what a manifest should state about it below.");

	switch (InSourceType)
	{
	case AssetProvenance::ECreationSourceType::Human: return EDigitalSourceTypeC2PA::DigitalCreation;
	case AssetProvenance::ECreationSourceType::DigitalCapture: return EDigitalSourceTypeC2PA::DigitalCapture;
	case AssetProvenance::ECreationSourceType::ComputationalCapture: return EDigitalSourceTypeC2PA::ComputationalCapture;
	case AssetProvenance::ECreationSourceType::PureAlgorithmicMedia: return EDigitalSourceTypeC2PA::AlgorithmicMedia;
	default: checkNoEntry(); return EDigitalSourceTypeC2PA::Other;
	}
}

EDigitalSourceTypeC2PA ToDigitalSourceType(AssetProvenance::EHumanEditType InEditType)
{
	static_assert(static_cast<int32>(AssetProvenance::EHumanEditType::Count) == 2,
		"EHumanEditType gained a value; say what a manifest should state about it below.");

	switch (InEditType)
	{
	case AssetProvenance::EHumanEditType::ManualTools: return EDigitalSourceTypeC2PA::HumanEdits;
	case AssetProvenance::EHumanEditType::AlgorithmicPass: return EDigitalSourceTypeC2PA::AlgorithmicallyEnhanced;
	default: checkNoEntry(); return EDigitalSourceTypeC2PA::Other;
	}
}

EDigitalSourceTypeC2PA ToDigitalSourceType(AssetProvenance::EGenerativeEditType InEditType)
{
	static_assert(static_cast<int32>(AssetProvenance::EGenerativeEditType::Count) == 3,
		"EGenerativeEditType gained a value; say what a manifest should state about it below.");

	switch (InEditType)
	{
	case AssetProvenance::EGenerativeEditType::AlteredExistingContent:
		return EDigitalSourceTypeC2PA::CompositeWithTrainedAlgorithmicMedia;
	case AssetProvenance::EGenerativeEditType::RegeneratedWholeOutput:
		return EDigitalSourceTypeC2PA::TrainedAlgorithmicMedia;
	case AssetProvenance::EGenerativeEditType::GeneratedCombinedElement:
		return EDigitalSourceTypeC2PA::CompositeSynthetic;
	default: checkNoEntry(); return EDigitalSourceTypeC2PA::Other;
	}
}

TOptional<EDigitalSourceTypeC2PA> ToDigitalSourceType(AssetProvenance::EPlacedSourceType InSourceType)
{
	static_assert(static_cast<int32>(AssetProvenance::EPlacedSourceType::Count) == 3,
		"EPlacedSourceType gained a value; say what a manifest should state about it below.");

	switch (InSourceType)
	{
	case AssetProvenance::EPlacedSourceType::Human:
		// Nothing, rather than an IRI saying a human did it: the field states that a model was involved, and one was not.
		return {};
	case AssetProvenance::EPlacedSourceType::GenerativeInPlace:
		return EDigitalSourceTypeC2PA::CompositeWithTrainedAlgorithmicMedia;
	case AssetProvenance::EPlacedSourceType::GenerativeElement:
		return EDigitalSourceTypeC2PA::CompositeSynthetic;
	default: checkNoEntry(); return {};
	}
}

EDigitalSourceTypeC2PA FindDigitalSourceType(FStringView InIri)
{
	// Derived from the table above rather than written out a second time, so that the two cannot come to disagree. Other is
	// the answer rather than a candidate, so the walk stops short of it.
	for (int32 Index = 0; Index < static_cast<int32>(EDigitalSourceTypeC2PA::Other); ++Index)
	{
		const EDigitalSourceTypeC2PA SourceType = static_cast<EDigitalSourceTypeC2PA>(Index);
		// Case sensitively, and said so, because FStringView's operator== compares ignoring case and the path part of one
		// of these IRIs is case sensitive - humanEdits and humanedits are not the same term.
		if (InIri.Equals(ToIri(SourceType), ESearchCase::CaseSensitive))
		{
			return SourceType;
		}
	}

	return EDigitalSourceTypeC2PA::Other;
}

bool IsGenerative(EDigitalSourceTypeC2PA InSourceType)
{
	static_assert(static_cast<int32>(EDigitalSourceTypeC2PA::Count) == 10,
		"EDigitalSourceTypeC2PA gained a value; decide below whether it says a model performed the work.");

	switch (InSourceType)
	{
	case EDigitalSourceTypeC2PA::TrainedAlgorithmicMedia:
	case EDigitalSourceTypeC2PA::CompositeWithTrainedAlgorithmicMedia:
	case EDigitalSourceTypeC2PA::CompositeSynthetic:
		return true;
	default:
		// Other included: an IRI this build does not know may well be generative, but saying so would be guessing.
		return false;
	}
}

TOptional<AssetProvenance::ECreationSourceType> FindCreationSourceType(EDigitalSourceTypeC2PA InSourceType)
{
	// A generative creation lands here as unset, because ECreationSourceType has no value for it on purpose: that claim
	// is only reachable through the overload carrying a disclosure. @see IGenericManifestReader::IsActionByAI.
	return DigitalSourceTypeDetail::FindVocabularyValue<AssetProvenance::ECreationSourceType>(InSourceType);
}

TOptional<AssetProvenance::EHumanEditType> FindHumanEditType(EDigitalSourceTypeC2PA InSourceType)
{
	return DigitalSourceTypeDetail::FindVocabularyValue<AssetProvenance::EHumanEditType>(InSourceType);
}

TOptional<AssetProvenance::EGenerativeEditType> FindGenerativeEditType(EDigitalSourceTypeC2PA InSourceType)
{
	return DigitalSourceTypeDetail::FindVocabularyValue<AssetProvenance::EGenerativeEditType>(InSourceType);
}

TOptional<AssetProvenance::EPlacedSourceType> FindPlacedSourceType(EDigitalSourceTypeC2PA InSourceType)
{
	// Human is deliberately not reachable from here: it is what a placement stating *no* field means, and this is only
	// ever handed a field that is present. @see IGenericManifestReader::GetPlacedSourceType, which is where that is decided.
	return DigitalSourceTypeDetail::FindVocabularyValue<AssetProvenance::EPlacedSourceType>(InSourceType);
}
}

#endif // WITH_C2PA
