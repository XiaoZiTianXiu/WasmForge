// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Graph/MovieGraphApvEncoderNode.h"

#include "MovieGraphApvMp4EncoderNode.generated.h"

/** A node which outputs APV video in MP4 files, without mips, that other applications can open. */
UCLASS(BlueprintType)
class UMovieGraphApvMp4EncoderNode final : public UMovieGraphApvEncoderNode
{
	GENERATED_BODY()

public:
	UMovieGraphApvMp4EncoderNode();

#if WITH_EDITOR
	virtual FText GetNodeTitle(const bool bGetDescriptive = false) const override;
	virtual FText GetKeywords() const override;
#endif

protected:
	//~ Begin UMovieGraphVideoOutputNode
	virtual const TCHAR* GetFilenameExtension() const override;
	//~ End UMovieGraphVideoOutputNode

	//~ Begin UMovieGraphApvEncoderNode
	virtual ETmvMediaTranscodeOutputFormat GetTranscodeOutputFormat() const override;
	virtual FName GetMuxerName() const override;
	virtual bool IsMipMappingEnabled() const override;
	virtual FString GetBurnInOutputName() const override;
	//~ End UMovieGraphApvEncoderNode
};
