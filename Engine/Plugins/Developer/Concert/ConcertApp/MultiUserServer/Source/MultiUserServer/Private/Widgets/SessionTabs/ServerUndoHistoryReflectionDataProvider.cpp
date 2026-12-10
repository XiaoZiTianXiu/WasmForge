// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ServerUndoHistoryReflectionDataProvider.h"

#include "Algo/AnyOf.h"

void UE::MultiUserServer::FServerUndoHistoryReflectionDataProvider::SetTransactionContext(const FConcertTransactionEventBase& InTransaction)
{
	TransactionContext = InTransaction;
}

bool UE::MultiUserServer::FServerUndoHistoryReflectionDataProvider::HasClassDisplayName(const FSoftClassPath& ClassPath) const
{
	return Algo::AnyOf(TransactionContext.ExportedObjects, [ClassPath](const FConcertExportedObject& Object)
	{
		return Object.ObjectId.ObjectClassPathName.ToString() == ClassPath.ToString();
	});
}

TOptional<FString> UE::MultiUserServer::FServerUndoHistoryReflectionDataProvider::GetClassDisplayName(const FSoftClassPath& ClassPath) const
{
	const FString AsString = ClassPath.ToString();
	int32 Index;
	if (AsString.FindLastChar(TEXT('/'), Index))
	{
		return AsString.RightChop(Index + 1);
	}

	return {};
}
