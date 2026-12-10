// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Tools/ModelessToolsContextFactory.h"

#include "DataStorage/Features.h"
#include "Tools/EdModeInteractiveToolsContext.h"
#include "ModelessToolsContext.h"
#include "Elements/Columns/TypedElementCompatibilityColumns.h"
#include "Elements/Framework/TypedElementQueryBuilder.h"
#include "Elements/Interfaces/TypedElementDataStorageInterface.h"

void UModelessToolsContextDataStorageFactory::RegisterQueries(UE::Editor::DataStorage::ICoreProvider& DataStorage)
{
	using namespace UE::Editor::DataStorage;
	using namespace UE::Editor::DataStorage::Queries;

	DataStorage.RegisterQuery(
		Select(TEXT("Add Tool Context Tag"),
			FObserver::OnAdd<FTypedElementUObjectColumn>(),
			[this](IQueryContext& Context, RowHandle Row, const FTypedElementUObjectColumn& ObjectColumn)
			{
				if (UEdModeInteractiveToolsContext* ToolsContext = Cast<UEdModeInteractiveToolsContext>(ObjectColumn.Object.Get()))
				{
					Context.AddColumn<FModelessToolsContext>(Row, FModelessToolsContext{});
				}
			})
		.Where()
			.None<FModelessToolsContext>()
		.Compile());
}
