// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Provenance/Interface/IProvenanceStandard.h"
#include "Templates/SharedPointer.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/NameTypes.h"

namespace UE::AssetProvenance
{
class FSigningSetupWorkflow;

/** What IAssetProvenanceModule hands out for a registered standard. Wraps every IDataProvenance it creates in FProxyDataProvenance. */
class FProxyProvenanceStandard : public IProvenanceStandard, public FNoncopyable
{
public:

	FProxyProvenanceStandard(
		const TSharedRef<IProvenanceStandard>& InInner, FName InStandardIdentifier, const TSharedRef<FSigningSetupWorkflow>& InWorkflow
		);

	using IProvenanceStandard::CreateNewByAI;

	//~ Begin IProvenanceStandard Interface
	virtual TUniquePtr<IDataProvenance> CreateNew(TFunctionRef<void(IActionMetaDataBuilder&)> InBuild, ECreationSourceType InSourceType) override;
	virtual TUniquePtr<IDataProvenance> CreateNewByAI(TFunctionRef<void(IActionBuilder&)> InBuild, TOptional<FAIUsageDisclosure> InDisclosure, TOptional<FPromptArgs> InPrompt) override;
	virtual TArray<FFileFormat> GetFormatsSupportedForReading() const override;
	virtual TUniquePtr<IContentFileProvenance> ReadEmbedded(IFileHandle& InContentFile, FStringView InFormat) override;
	virtual TUniquePtr<IDataProvenance> ImportEmbedded(IFileHandle& InContentFile, FStringView InFormat) override;
	virtual TArray<FFileFormat> GetFormatsSupportedForEmbedding() const override;
	virtual FSidecarFileInfo GetSidecarInfo() const override;
	virtual TUniquePtr<IContentFileProvenance> ReadSidecar(IFileHandle& InContentFile, IFileHandle& InSidecarFile, FStringView InFormat) override;
	virtual TUniquePtr<IDataProvenance> ImportSidecar(IFileHandle& InContentFile, IFileHandle& InSidecarFile, FStringView InFormat) override;
	virtual TUniquePtr<IDataProvenance> LoadProvenanceData(FArchive& InProvenanceArchive) override;
	//~ End IProvenanceStandard Interface

private:

	/** The standard being proxied. */
	const TSharedRef<IProvenanceStandard> Inner;

	/** The identifier Inner was registered with. */
	const FName StandardIdentifier;

	/** Handed to the data this creates, which sets up signing before each signing call. */
	const TSharedRef<FSigningSetupWorkflow> Workflow;
};
}
