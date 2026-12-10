// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MetaSoundDiscoveryToolset.h"

#include "Algo/AnyOf.h"
#include "Kismet/KismetSystemLibrary.h"
#include "MetaSoundToolsetLibrary.h"
#include "MetaSoundToolsetUtils.h"
#include "MetasoundEditorSubsystem.h"

bool UMetaSoundDiscoveryToolset::IsToolsetHidden_Implementation(const TScriptInterface<IToolsetPermissionProvider>& Provider) const
{
	// Every tool here serves placing nodes, which a restricted editor withholds.
	return Super::IsToolsetHidden_Implementation(Provider) || UE::MetaSoundToolset::IsRestrictedMode();
}

UMetaSoundNodeClassSearchAsyncResult* UMetaSoundDiscoveryToolset::FindNodeClasses(
	const FString& Pattern,
	const TArray<FString>& Inputs,
	const TArray<FString>& Outputs,
	bool bIncludeNonAddable,
	int32 MaxResults,
	int32 FirstResult,
	int32 MaxPerGroup)
{
	return UMetaSoundEditorSubsystem::GetConstChecked().FindNodeClasses(
		Pattern, Inputs, Outputs, bIncludeNonAddable, MaxResults, FirstResult, MaxPerGroup);
}

FMetaSoundNodeClassPins UMetaSoundDiscoveryToolset::DescribeNodeClass(
	const FString& Namespace, const FString& Name, const FString& Variant)
{
	return UMetaSoundEditorSubsystem::GetConstChecked().DescribeNodeClass(
		FMetasoundFrontendClassName(FName(*Namespace), FName(*Name), FName(*Variant)));
}

TArray<FMetasoundFrontendVersion> UMetaSoundDiscoveryToolset::GetAllInterfaces()
{
	return UMetaSoundEditorSubsystem::GetAllInterfaces();
}

FMetaSoundInterfaceInfo UMetaSoundDiscoveryToolset::GetInterfaceInfo(const FString& InterfaceName)
{
	return UMetaSoundEditorSubsystem::GetInterfaceInfo(FName(*InterfaceName));
}

TArray<FMetaSoundDataTypeInfo> UMetaSoundDiscoveryToolset::FindGraphMemberDataTypes(const FString& Pattern)
{
	TArray<FString> Terms;
	Pattern.ParseIntoArrayWS(Terms);

	TArray<FMetaSoundDataTypeInfo> DataTypes = UMetaSoundEditorSubsystem::GetGraphMemberDataTypes();
	DataTypes.RemoveAll([&Terms](const FMetaSoundDataTypeInfo& Info)
	{
		const FString DataTypeName = Info.DataTypeName.ToString();
		return Algo::AnyOf(Terms, [&DataTypeName](const FString& Term) { return !DataTypeName.Contains(Term); });
	});
	return DataTypes;
}

FMetaSoundDataTypeInfo UMetaSoundDiscoveryToolset::GetDataTypeInfo(const FString& DataTypeName)
{
	return UMetaSoundEditorSubsystem::GetDataTypeInfo(FName(*DataTypeName));
}

TArray<FName> UMetaSoundDiscoveryToolset::FindRegisteredPages()
{
	return UE::MetaSoundToolset::Library::GetProjectPages();
}
