// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Provenance/Proxy/ProxyProvenanceStandard.h"

#include "Provenance/Proxy/ProxyDataProvenance.h"
#include "Provenance/Signing/SigningSetupWorkflow.h"

namespace UE::AssetProvenance::ProxyProvenanceStandardDetail
{
/** @return InCreated wrapped in a proxy, or null if InCreated is null. */
static TUniquePtr<IDataProvenance> Wrap(
	TUniquePtr<IDataProvenance> InCreated, FName InStandardIdentifier, const TSharedRef<FSigningSetupWorkflow>& InWorkflow
	)
{
	if (!InCreated)
	{
		return nullptr;
	}
	return MakeUnique<FProxyDataProvenance>(MoveTemp(InCreated), InStandardIdentifier, InWorkflow);
}
}

namespace UE::AssetProvenance
{
FProxyProvenanceStandard::FProxyProvenanceStandard(
	const TSharedRef<IProvenanceStandard>& InInner, FName InStandardIdentifier, const TSharedRef<FSigningSetupWorkflow>& InWorkflow
	)
	: Inner(InInner)
	, StandardIdentifier(InStandardIdentifier)
	, Workflow(InWorkflow)
{
}

TUniquePtr<IDataProvenance> FProxyProvenanceStandard::CreateNew(TFunctionRef<void(IActionMetaDataBuilder&)> InBuild, ECreationSourceType InSourceType)
{
	TUniquePtr<IDataProvenance> Created = Inner->CreateNew(InBuild, InSourceType);
	return ProxyProvenanceStandardDetail::Wrap(MoveTemp(Created), StandardIdentifier, Workflow);
}

TUniquePtr<IDataProvenance> FProxyProvenanceStandard::CreateNewByAI(
	TFunctionRef<void(IActionBuilder&)> InBuild, TOptional<FAIUsageDisclosure> InDisclosure, TOptional<FPromptArgs> InPrompt
	)
{
	TUniquePtr<IDataProvenance> Created = Inner->CreateNewByAI(InBuild, MoveTemp(InDisclosure), MoveTemp(InPrompt));
	return ProxyProvenanceStandardDetail::Wrap(MoveTemp(Created), StandardIdentifier, Workflow);
}

TArray<FFileFormat> FProxyProvenanceStandard::GetFormatsSupportedForReading() const
{
	return Inner->GetFormatsSupportedForReading();
}

TUniquePtr<IContentFileProvenance> FProxyProvenanceStandard::ReadEmbedded(IFileHandle& InContentFile, FStringView InFormat)
{
	return Inner->ReadEmbedded(InContentFile, InFormat);
}

TUniquePtr<IDataProvenance> FProxyProvenanceStandard::ImportEmbedded(IFileHandle& InContentFile, FStringView InFormat)
{
	TUniquePtr<IDataProvenance> Imported = Inner->ImportEmbedded(InContentFile, InFormat);
	return ProxyProvenanceStandardDetail::Wrap(MoveTemp(Imported), StandardIdentifier, Workflow);
}

TArray<FFileFormat> FProxyProvenanceStandard::GetFormatsSupportedForEmbedding() const
{
	return Inner->GetFormatsSupportedForEmbedding();
}

FSidecarFileInfo FProxyProvenanceStandard::GetSidecarInfo() const
{
	return Inner->GetSidecarInfo();
}

TUniquePtr<IContentFileProvenance> FProxyProvenanceStandard::ReadSidecar(IFileHandle& InContentFile, IFileHandle& InSidecarFile, FStringView InFormat)
{
	return Inner->ReadSidecar(InContentFile, InSidecarFile, InFormat);
}

TUniquePtr<IDataProvenance> FProxyProvenanceStandard::ImportSidecar(IFileHandle& InContentFile, IFileHandle& InSidecarFile, FStringView InFormat)
{
	TUniquePtr<IDataProvenance> Imported = Inner->ImportSidecar(InContentFile, InSidecarFile, InFormat);
	return ProxyProvenanceStandardDetail::Wrap(MoveTemp(Imported), StandardIdentifier, Workflow);
}

TUniquePtr<IDataProvenance> FProxyProvenanceStandard::LoadProvenanceData(FArchive& InProvenanceArchive)
{
	TUniquePtr<IDataProvenance> Loaded = Inner->LoadProvenanceData(InProvenanceArchive);
	return ProxyProvenanceStandardDetail::Wrap(MoveTemp(Loaded), StandardIdentifier, Workflow);
}
}
