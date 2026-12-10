// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AxFMaterialObjectNode.h"

UAxFMaterialObjectNode::UAxFMaterialObjectNode() {}

void UAxFMaterialObjectNode::InitializeAxFMaterialObjectNode(const FString &UniqueID, const FString &DisplayLabel)
{
    InitializeNode(UniqueID, DisplayLabel, EInterchangeNodeContainerType::TranslatedAsset);
}

FString UAxFMaterialObjectNode::GetTypeName() const
{
    FString TypeName = TEXT("AxFMaterialObjectNode");
    return TypeName;
}

const TOptional<FString> UAxFMaterialObjectNode::GetPayloadKey() const
{
    FString PayloadKey;

    UE::Interchange::FAttributeKey PayloadKeyAttributeName(TEXT("__PayloadKey__"));
    if (!Attributes->ContainAttribute(PayloadKeyAttributeName))
    {
        return TOptional<FString>();
    }

    UE::Interchange::FAttributeStorage::TAttributeHandle<FString> AttributeHandle =
        Attributes->GetAttributeHandle<FString>(PayloadKeyAttributeName);
    if (!AttributeHandle.IsValid())
    {
        return TOptional<FString>();
    }

    UE::Interchange::EAttributeStorageResult Result = AttributeHandle.Get(PayloadKey);
    if (!UE::Interchange::IsAttributeStorageResultSuccess(Result))
    {
        LogAttributeStorageErrors(Result, TEXT("UAxFMaterialObjectNode.GetPayLoadKey"), PayloadKeyAttributeName);
        return TOptional<FString>();
    }

    return TOptional(PayloadKey);
}

void UAxFMaterialObjectNode::SetPayloadKey(const FString &PayloadKey)
{
    UE::Interchange::FAttributeKey PayloadKeyAttributeName(TEXT("__PayloadKey__"));
    UE::Interchange::EAttributeStorageResult Result = Attributes->RegisterAttribute(PayloadKeyAttributeName, PayloadKey);
    if (!UE::Interchange::IsAttributeStorageResultSuccess(Result))
    {
        LogAttributeStorageErrors(Result, TEXT("UAxFMaterialObjectNode.SetPayLoadKey"), PayloadKeyAttributeName);
    }
}