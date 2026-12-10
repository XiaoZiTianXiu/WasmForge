// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Provenance/Proxy/ProxyDataProvenance.h"

#include "Misc/AssertionMacros.h"
#include "Provenance/Signing/SigningSetupWorkflow.h"

namespace UE::AssetProvenance
{
FProxyDataProvenance::FProxyDataProvenance(
	TUniquePtr<IDataProvenance> InInner, FName InStandardIdentifier, const TSharedRef<FSigningSetupWorkflow>& InWorkflow
	)
	: Inner(MoveTemp(InInner))
	, StandardIdentifier(InStandardIdentifier)
	, Workflow(InWorkflow)
{
	check(Inner);
}

const IProvenanceReader& FProxyDataProvenance::Read() const
{
	return Inner->Read();
}

IManifestBuilder& FProxyDataProvenance::EditWorkingManifest()
{
	return Inner->EditWorkingManifest();
}

void FProxyDataProvenance::Save(FArchive& OutProvenanceArchive)
{
	Inner->Save(OutProvenanceArchive);
}

TValueOrError<TSharedRef<ICapturedIngredient>, FCaptureAsIngredientError> FProxyDataProvenance::CaptureAsIngredient()
{
	return Inner->CaptureAsIngredient();
}

bool FProxyDataProvenance::HasUnsignedChanges() const
{
	return Inner->HasUnsignedChanges();
}

bool FProxyDataProvenance::HasSensitiveInfo() const
{
	return Inner->HasSensitiveInfo();
}

FSensitiveDataCollection FProxyDataProvenance::CollectSensitiveInfo(
	ISensitiveDataCollector& InCollector, const ISensitivityAnalyzer* InAnalyzer
	) const
{
	return Inner->CollectSensitiveInfo(InCollector, InAnalyzer);
}

TValueOrError<void, FSignAndEmbedError> FProxyDataProvenance::SignAndEmbedTo(
	IFileHandle& InSourceFile,
	IFileHandle& InDestinationFile,
	FStringView InFormat,
	const FSensitiveDataPolicy& InSensitiveData,
	const FSignAndEmbedToOptions& InOptions
	)
{
	Workflow->EnsureSigningSetUp(StandardIdentifier);
	return Inner->SignAndEmbedTo(InSourceFile, InDestinationFile, InFormat, InSensitiveData, InOptions);
}

TValueOrError<void, FSignToSidecarError> FProxyDataProvenance::SignToSidecar(
	IFileHandle& InContentFile,
	IFileHandle& OutSidecarFile,
	FStringView InFormat,
	const FSensitiveDataPolicy& InSensitiveData,
	const FSignToSidecarOptions& InOptions
	)
{
	Workflow->EnsureSigningSetUp(StandardIdentifier);
	return Inner->SignToSidecar(InContentFile, OutSidecarFile, InFormat, InSensitiveData, InOptions);
}

TValueOrError<FSignAndEmbedReport, FSignAndEmbedError> FProxyDataProvenance::SignAndEmbedCustom(
	IProvenanceEmbedder& InEmbedder, const FSensitiveDataPolicy& InSensitiveData, const FSignAndEmbedCustomOptions& InOptions
	)
{
	Workflow->EnsureSigningSetUp(StandardIdentifier);
	return Inner->SignAndEmbedCustom(InEmbedder, InSensitiveData, InOptions);
}
}
