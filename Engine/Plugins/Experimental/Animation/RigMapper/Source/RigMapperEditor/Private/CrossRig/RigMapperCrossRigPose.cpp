// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CrossRig/RigMapperCrossRigPose.h"

const FRigMapperPoseValue* FRigMapperPoseSnapshot::FindValue(const FString& InName) const
{
	return Values.FindByPredicate([&InName](const FRigMapperPoseValue& InValue)
	{
		// Case-sensitive: bare FString::operator== is Stricmp, and these names are text elsewhere.
		return InValue.Name.Equals(InName, ESearchCase::CaseSensitive);
	});
}

void FRigMapperPoseSnapshot::SetValue(const FString& InName, double InValue)
{
	if (InName.IsEmpty())
	{
		return;
	}

	// const_cast avoided: replace in place through the iterator when found, else append.
	for (FRigMapperPoseValue& Existing : Values)
	{
		if (Existing.Name.Equals(InName, ESearchCase::CaseSensitive))
		{
			Existing.Value = InValue;
			return;
		}
	}

	Values.Add(FRigMapperPoseValue(InName, InValue));
}

void FRigMapperPoseSnapshot::Reset()
{
	Values.Reset();
	CapturedAtUtc = FDateTime(0);
}

FString FRigMapperPoseSnapshot::ToString() const
{
	if (CapturedAtUtc.GetTicks() == 0)
	{
		return FString::Printf(TEXT("%d values (%s)"), Values.Num(), *LexToString(Provider));
	}

	return FString::Printf(TEXT("%d values (%s, captured %s)"),
		Values.Num(), *LexToString(Provider), *CapturedAtUtc.ToString());
}

FString FRigMapperPosePair::ToString() const
{
	return FString::Printf(TEXT("'%s': source [%s], reference [%s]"),
		*Label, *Source.ToString(), *TargetReference.ToString());
}

const FRigMapperPosePair* FRigMapperPoseLibrary::FindPair(const FString& InLabel) const
{
	return Pairs.FindByPredicate([&InLabel](const FRigMapperPosePair& InPair)
	{
		return InPair.Label.Equals(InLabel, ESearchCase::CaseSensitive);
	});
}

bool FRigMapperPoseLibrary::CommitCurrentPair(const FString& InLabel, FString& OutError)
{
	if (InLabel.IsEmpty())
	{
		OutError = TEXT("A pose pair needs a label.");
		return false;
	}

	if (FindPair(InLabel) != nullptr)
	{
		OutError = FString::Printf(TEXT("A pose pair labeled '%s' already exists."), *InLabel);
		return false;
	}

	if (SourceBuffer.IsEmpty())
	{
		OutError = TEXT("The source pose has not been captured.");
		return false;
	}

	if (TargetReferenceBuffer.IsEmpty())
	{
		// Deliberately the REFERENCE buffer: the mapped buffer is feedback, and committing it would
		// teach the definition its own output back as ground truth.
		OutError = TEXT("The target reference pose has not been captured.");
		return false;
	}

	FRigMapperPosePair NewPair;
	NewPair.Label = InLabel;
	NewPair.Source = SourceBuffer;
	NewPair.TargetReference = TargetReferenceBuffer;
	NewPair.CapturedAtUtc = FDateTime::UtcNow();
	Pairs.Add(NewPair);

	return true;
}

bool FRigMapperPoseLibrary::RemovePair(const FString& InLabel)
{
	const int32 RemovedCount = Pairs.RemoveAll([&InLabel](const FRigMapperPosePair& InPair)
	{
		return InPair.Label.Equals(InLabel, ESearchCase::CaseSensitive);
	});

	return RemovedCount > 0;
}

FString FRigMapperPoseLibrary::ToString() const
{
	return FString::Printf(TEXT("%d pose pairs (buffers: source [%s], reference [%s], mapped [%s])"),
		Pairs.Num(),
		*SourceBuffer.ToString(),
		*TargetReferenceBuffer.ToString(),
		*TargetMappedBuffer.ToString());
}

FString LexToString(ERigMapperPoseCaptureProvider InProvider)
{
	switch (InProvider)
	{
	case ERigMapperPoseCaptureProvider::Curves:
		return TEXT("Curves");
	case ERigMapperPoseCaptureProvider::AnimFrame:
		return TEXT("AnimFrame");
	case ERigMapperPoseCaptureProvider::ControlRigControls:
		return TEXT("ControlRigControls");
	default:
		return TEXT("Unknown");
	}
}

FString LexToString(ERigMapperPoseBuffer InBuffer)
{
	switch (InBuffer)
	{
	case ERigMapperPoseBuffer::Source:
		return TEXT("Source");
	case ERigMapperPoseBuffer::TargetReference:
		return TEXT("TargetReference");
	case ERigMapperPoseBuffer::TargetMapped:
		return TEXT("TargetMapped");
	default:
		return TEXT("Unknown");
	}
}
