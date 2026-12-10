// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Provenance/Interface/IDataProvenance.h"
#include "Templates/SharedPointer.h"
#include "Templates/UniquePtr.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/NameTypes.h"

namespace UE::AssetProvenance
{
class FSigningSetupWorkflow;

/** Wraps the data a registered standard creates, and sets up signing before each signing call. */
class FProxyDataProvenance : public IDataProvenance, public FNoncopyable
{
public:

	/** @param InInner Must not be null. */
	FProxyDataProvenance(TUniquePtr<IDataProvenance> InInner, FName InStandardIdentifier, const TSharedRef<FSigningSetupWorkflow>& InWorkflow);

	//~ Begin IDataProvenance Interface
	virtual const IProvenanceReader& Read() const override;
	virtual IManifestBuilder& EditWorkingManifest() override;
	virtual void Save(FArchive& OutProvenanceArchive) override;
	virtual TValueOrError<TSharedRef<ICapturedIngredient>, FCaptureAsIngredientError> CaptureAsIngredient() override;
	virtual bool HasUnsignedChanges() const override;
	virtual bool HasSensitiveInfo() const override;
	virtual FSensitiveDataCollection CollectSensitiveInfo(ISensitiveDataCollector& InCollector, const ISensitivityAnalyzer* InAnalyzer) const override;
	virtual TValueOrError<void, FSignAndEmbedError> SignAndEmbedTo(IFileHandle& InSourceFile, IFileHandle& InDestinationFile, FStringView InFormat, const FSensitiveDataPolicy& InSensitiveData, const FSignAndEmbedToOptions& InOptions) override;
	virtual TValueOrError<void, FSignToSidecarError> SignToSidecar(IFileHandle& InContentFile, IFileHandle& OutSidecarFile, FStringView InFormat, const FSensitiveDataPolicy& InSensitiveData, const FSignToSidecarOptions& InOptions) override;
	virtual TValueOrError<FSignAndEmbedReport, FSignAndEmbedError> SignAndEmbedCustom(IProvenanceEmbedder& InEmbedder, const FSensitiveDataPolicy& InSensitiveData, const FSignAndEmbedCustomOptions& InOptions) override;
	//~ End IDataProvenance Interface

private:

	/** The provenance data being proxied. */
	const TUniquePtr<IDataProvenance> Inner;

	/** The identifier the standard that created Inner was registered with. */
	const FName StandardIdentifier;

	/** Sets up signing before each signing call. */
	const TSharedRef<FSigningSetupWorkflow> Workflow;
};
}
