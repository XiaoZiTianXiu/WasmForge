// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.


#pragma once

#include "MetasoundCatCastingNode.h"
#include "MetasoundFrontendDocument.h"
#include "Templates/SharedPointer.h"
#include "MetasoundChannelAgnosticAutoTypes.h"

#include "MetasoundCatMixerNode.generated.h"


USTRUCT()
struct FMetaSoundCatMixingNodeConfiguration : public FMetaSoundFrontendNodeConfiguration
{
	GENERATED_BODY()

	FMetaSoundCatMixingNodeConfiguration() = default;

	UPROPERTY(EditAnywhere, Category = General, DisplayName = "Format")
	EMetasoundChannelAgnosticNodeFormatChooser FormatChoosingMethod = EMetasoundChannelAgnosticNodeFormatChooser::Source; 

	UPROPERTY(EditAnywhere, Category = General, meta = (GetOptions="MetasoundCatCastingOptionsHelper.GetCastingOptions", EditCondition = "FormatChoosingMethod == EMetasoundChannelAgnosticNodeFormatChooser::Custom", EditConditionHides))
	FName CustomMixFormat = Metasound::FDiscreteChannelAgnosticType::GetDefaultCatFormat();

	UPROPERTY(EditAnywhere, Category = General, meta = (ClampMin=1, ClampMax=100))
	int32 NumInputs = 1;
	
	virtual TInstancedStruct<FMetasoundFrontendClassInterface> OverrideDefaultInterface(const FMetasoundFrontendClass& InNodeClass) const override;
	virtual TSharedPtr<const Metasound::IOperatorData> GetOperatorData() const override;
};
