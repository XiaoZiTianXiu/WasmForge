// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TedsEditorPerformanceFactory.h"

#include "Diagnostics/EditorDiagnosticsColumns.h"
#include "Elements/Framework/TypedElementQueryBuilder.h"

void UTedsEditorPerformanceFactory::RegisterQueries(UE::Editor::DataStorage::ICoreProvider& DataStorage)
{
	using namespace UE::Editor::DataStorage;
	using namespace UE::Editor::DataStorage::Queries;

	DiagnosticWarningQueryHandle = DataStorage.RegisterQuery(
		Select()
			.ReadOnly<FEditorPerformanceWarningColumn>()
		.Where()
		.Compile());

	DiagnosticCriticalQueryHandle = DataStorage.RegisterQuery(
		Select()
			.ReadOnly<FEditorPerformanceCriticalColumn>()
		.Where()
		.Compile());
}