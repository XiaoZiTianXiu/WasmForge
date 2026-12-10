// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Nodes/String/DataLinkNodeStringBuilder.h"
#include "DataLinkCoreTypes.h"
#include "DataLinkExecutor.h"
#include "DataLinkNames.h"
#include "DataLinkPinBuilder.h"
#include "Nodes/String/DataLinkStringBuilder.h"

void UDataLinkNodeStringBuilder::OnBuildPins(FDataLinkPinBuilder& Inputs, FDataLinkPinBuilder& Outputs) const
{
	FDataLinkStringBuilder(Segments, Tokens)
		.BuildInputPins(Inputs);

	Outputs.Add(UE::DataLink::OutputDefault)
		.SetStruct<FDataLinkString>();
}

EDataLinkExecutionReply UDataLinkNodeStringBuilder::OnExecute(FDataLinkExecutor& InExecutor) const
{
	const FDataLinkNodeInstance& NodeInstance = InExecutor.GetNodeInstance(this);

	const FDataLinkOutputDataViewer& OutputDataViewer = NodeInstance.GetOutputDataViewer();

	FDataLinkString& OutputString = OutputDataViewer.Get<FDataLinkString>(UE::DataLink::OutputDefault);

	const FDataLinkStringBuilder StringBuilder(Segments, Tokens);
	if (StringBuilder.BuildString(NodeInstance.GetInputDataViewer(), OutputString.Value))
	{
		InExecutor.Next(this);
	}
	else
	{
		InExecutor.Fail(this);
	}

	return EDataLinkExecutionReply::Handled;
}

#if WITH_EDITOR
void UDataLinkNodeStringBuilder::PostEditChangeProperty(FPropertyChangedEvent& InPropertyChangedEvent)
{
	Super::PostEditChangeProperty(InPropertyChangedEvent);

	if (InPropertyChangedEvent.GetMemberPropertyName() == GET_MEMBER_NAME_CHECKED(UDataLinkNodeStringBuilder, Segments))
	{
		FDataLinkStringBuilder::GatherTokens(Segments, Tokens);
	}
}
#endif
