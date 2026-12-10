// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_TESTS

#include "Elements/Framework/TypedElementTestColumns.h"
#include "Elements/Interfaces/TypedElementDataStorageInterface.h"

#include "DataStorage/Features.h"
#include "Elements/Framework/TypedElementQueryBuilder.h"
#include "Elements/Interfaces/TypedElementDataStorageInterface.h"

#include "Misc/AutomationTest.h"

namespace UE::Editor::DataStorage::Tests
{
	using namespace UE::Editor::DataStorage::Queries;
	
	BEGIN_DEFINE_SPEC(CommandBufferTimingTestFixture, "Editor.DataStorage.CommandBufferTiming", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
		
		ICoreProvider* TedsInterface = nullptr;
	
		const FName TestTableName = "TestTable_CommandBufferTest";
		const FName TestEmptyTableName = "TestEmptyTable_CommandBufferTest";
	
		TableHandle TestTable = InvalidTableHandle;
		TableHandle TestEmptyTable = InvalidTableHandle;
	
		RowHandle TestRow  = InvalidRowHandle;
		QueryHandle Query = InvalidQueryHandle;
		QueryHandle Query2 = InvalidQueryHandle;
	
		enum EColumnState : int
		{
			BeforeQuery = 0,
			QueryRun = 1,
			CommandRun = 2
		};
	
		// Command to update the value of TestInt to CommandRun
		struct FTestCommand
		{
			void operator()()
			{
				if (Storage)
				{
					if (FTestColumnInt* TestColumnInt = Storage->GetColumn<FTestColumnInt>(Row))
					{
						TestColumnInt->TestInt = CommandRun;
					}
				}
			}
			
			ICoreProvider* Storage;
			RowHandle Row;
		};

		int32 ReentrantCommandPushCount = 0;
		int32 ReentrantCommandExecutionCount = 0;
		int32 ProcessorTestFramesRemaining = 0;
		FTSTicker::FDelegateHandle ProcessorTestTickerHandle;

		// Leaves work in the queue that the running flush is not processing, so a nested flush gets past the
		// early out for an empty queue.
		struct FQueueFillerCommand
		{
			void operator()()
			{
			}
		};

		// Calls back into TEDS the way a real deferred command does. The guarded call opens an FActiveCallScope,
		// which would trigger a nested flush and a second execution if a flush ever ran without the outermost
		// call counted.
		struct FReentrantCommand
		{
			void operator()()
			{
				++(*ExecutionCount);
				// Only call back on the first execution, otherwise a re-entering flush recurses without bound.
				if (*ExecutionCount == 1)
				{
					Storage->RunQuery(NestedQuery, CreateDirectQueryCallbackBinding(
						[](IDirectQueryContext& Context, RowHandle Row, FTestColumnInt& IntColumn)
						{
							Context.PushCommand(FQueueFillerCommand{});
						}));
				}
			}

			ICoreProvider* Storage = nullptr;
			QueryHandle NestedQuery = InvalidQueryHandle;
			int32* ExecutionCount = nullptr;
		};

		FReentrantCommand MakeReentrantCommand()
		{
			return FReentrantCommand
			{
				.Storage = TedsInterface,
				.NestedQuery = Query2,
				.ExecutionCount = &ReentrantCommandExecutionCount
			};
		}

		// Pushes a single command no matter how many rows the query matches, so the execution count measures
		// re-execution of one command rather than the number of matching rows.
		void PushReentrantCommandOnce(ICommonQueryContext& Context)
		{
			if (ReentrantCommandPushCount == 0)
			{
				++ReentrantCommandPushCount;
				Context.PushCommand(MakeReentrantCommand());
			}
		}

		void RegisterTables()
		{
			TestTable = TedsInterface->FindTable(TestTableName);
			if (TestTable == InvalidTableHandle)
			{
				TestTable = TedsInterface->RegisterTable<FTestColumnInt>(TestTableName);
			}
			
			TestEmptyTable = TedsInterface->FindTable(TestEmptyTableName);
			if (TestEmptyTable == InvalidTableHandle)
			{
				TestEmptyTable = TedsInterface->RegisterTable(TestEmptyTableName);
			}
		}
		
		RowHandle CreateTestRow(TableHandle InTableHandle)
		{
			TestRow = TedsInterface->AddRow(InTableHandle);
			return TestRow;
		}

		QueryHandle RegisterQuery(FQueryDescription&& QueryDesc)
		{
			Query = TedsInterface->RegisterQuery(MoveTemp(QueryDesc));
			return Query;
		}
	
		void Cleanup()
		{
			TedsInterface->RemoveRow(TestRow);
			TedsInterface->UnregisterQuery(Query);
			TedsInterface->UnregisterQuery(Query2);
			TedsInterface = nullptr;
		}
	
	END_DEFINE_SPEC(CommandBufferTimingTestFixture)

	void CommandBufferTimingTestFixture::Define()
	{
		BeforeEach([this]()
		{
			TedsInterface = GetMutableDataStorageFeature<ICoreProvider>(StorageFeatureName);
			checkf(TedsInterface != nullptr, TEXT("Cannot run editor data storage tests without initialiing the TEDS interface"));
		
			RegisterTables();
		});
		
		xDescribe("CommandBuffer", [this]
		{
			It("Direct Query: Pushed Command should run immediately after direct query is run", [this]
			{
				// Create test row and set initial value of command
				{
					CreateTestRow(TestTable);
					
					FTestColumnInt* IntColumn = TedsInterface->GetColumn<FTestColumnInt>(TestRow);
					if (TestNotNull("Expected IntColumn to be present on row before query", IntColumn))
					{
						IntColumn->TestInt = BeforeQuery;
					}
				}
					
				// Run a direct query with a command to update value of the test column
				{
					FQueryDescription QueryDesc = Select().ReadWrite<FTestColumnInt>().Compile();
					Query = RegisterQuery(MoveTemp(QueryDesc));
						
					TedsInterface->RunQuery(Query, CreateDirectQueryCallbackBinding([this](IDirectQueryContext& Context, RowHandle Row, FTestColumnInt& IntColumn)
					{
						IntColumn.TestInt = QueryRun;
						Context.PushCommand(FTestCommand{.Storage = TedsInterface, .Row = Row});
					}));
				}
					
				// Check value of column post query run (the command is expected to have run at this point)
				{
					FTestColumnInt* IntColumn = TedsInterface->GetColumn<FTestColumnInt>(TestRow);
					if (TestNotNull("Expected IntColumn to be present on row after query", IntColumn))
					{
						TestTrue("Expected command to be run right after the direct query i.e IntColumn value to be CommandRun", IntColumn->TestInt == CommandRun);
					}
				}
			});
				
			It("Observer: Pushed Command should run immediately after observer is run", [this]
			{
				// Create test row without the column
				{
					CreateTestRow(TestEmptyTable);
					
					FTestColumnInt* IntColumn = TedsInterface->GetColumn<FTestColumnInt>(TestRow);
					TestNull("Expected IntColumn to NOT be present on row", IntColumn);
				}
					
				// Create an observer to look for addition of IntColumn and change the value in the callback and in a command
				{
					FQueryDescription QueryDesc =
						Select(
							TEXT("On TestIntColumn Added"),
							FObserver::OnAdd<FTestColumnInt>().SetExecutionMode(EExecutionMode::GameThread),
							[this](IQueryContext& Context, RowHandle Row, FTestColumnInt& IntColumn)
							{
								IntColumn.TestInt = QueryRun;
								Context.PushCommand(FTestCommand{.Storage = TedsInterface, .Row = Row});
							})
						.Compile();
					
					RegisterQuery(MoveTemp(QueryDesc));
				}
					
				// Add FTestColumnInt to row and check value
				{
					// This will run the observer which will then push the command, which is expected to run immediately after.
					TedsInterface->AddColumn(TestRow, FTestColumnInt{.TestInt = BeforeQuery});
					
					FTestColumnInt* IntColumn = TedsInterface->GetColumn<FTestColumnInt>(TestRow);
					if (TestNotNull("Expected IntColumn to be present on row", IntColumn))
					{
						TestTrue("Expected observer and command to be run i.e IntColumn value to be CommandRun", IntColumn->TestInt == CommandRun);
					}
				}
			});
				
			Describe("Processor: Pushed Command should run between the two processors (i.e when a tick phase ends)", [this]()
			{
				// Create the test row and set the initial value
				BeforeEach([this]()
				{
					CreateTestRow(TestTable);
						
					FTestColumnInt* IntColumn = TedsInterface->GetColumn<FTestColumnInt>(TestRow);
					if (TestNotNull("Expected IntColumn to be present on row before query", IntColumn))
					{
						IntColumn->TestInt = BeforeQuery;
					}
				});
					
				// Create the processors and then wait a frame to allow them to run
				LatentIt("", EAsyncExecution::TaskGraphMainTick, [this](const FDoneDelegate Done)
				{
					// Procesor to update the value of the column and push a command to update it again
					FQueryDescription UpdateQueryDesc = 
						Select(
						TEXT("Update TestInt Value"),
						FProcessor(EQueryTickPhase::PrePhysics, TedsInterface->GetQueryTickGroupName(EQueryTickGroups::Update))
						.SetExecutionMode(EExecutionMode::GameThread),
						[this](IQueryContext& Context, RowHandle Row, FTestColumnInt& IntColumn)
							{
								IntColumn.TestInt = QueryRun;
								Context.PushCommand(FTestCommand{.Storage = TedsInterface, .Row = Row});
							}
						)
					.Compile();
						
					Query = TedsInterface->RegisterQuery(MoveTemp(UpdateQueryDesc));
								
					// Processor to check the value of the column, it is expected that the command pushed by the previous processor is run before this processor
					// since it is in the next tick phase
					FQueryDescription CheckQueryDesc = 
						Select(
						TEXT("Check TestInt Value"),
						FProcessor(EQueryTickPhase::PostPhysics, TedsInterface->GetQueryTickGroupName(EQueryTickGroups::Update))
						.SetExecutionMode(EExecutionMode::GameThread),
						[this](IQueryContext& Context, RowHandle Row, const FTestColumnInt& IntColumn)
							{
								TestTrue("Expected command from processor in previous phase to be run i.e IntColumn value to be CommandRun", IntColumn.TestInt == CommandRun);
							}
						)
					.Compile();
						
					Query2 = TedsInterface->RegisterQuery(MoveTemp(CheckQueryDesc));
						
					// Wait a frame so the processors are run
					FTSTicker::GetCoreTicker().AddTicker(
						FTickerDelegate::CreateLambda([Done](float)
						{
							Done.Execute();
							return false;
						}),
						0.0f
					);
				});

				// Sanity check the values after all the tests are run
				AfterEach([this]()
				{
					FTestColumnInt* IntColumn = TedsInterface->GetColumn<FTestColumnInt>(TestRow);
					if (TestNotNull("Expected IntColumn to be present on row after processor", IntColumn))
					{
						TestTrue("Expected IntColumn value to still be CommandRun", IntColumn->TestInt == CommandRun);
					}
				});
				
			});
		});
		
		Describe("CommandBuffer reentrancy", [this]
		{
			BeforeEach([this]()
			{
				ReentrantCommandPushCount = 0;
				ReentrantCommandExecutionCount = 0;
				ProcessorTestFramesRemaining = 30;

				CreateTestRow(TestTable);
				Query2 = TedsInterface->RegisterQuery(Select().ReadWrite<FTestColumnInt>().Compile());
			});

			It("Direct Query: a command that calls back into TEDS should run exactly once", [this]
			{
				Query = TedsInterface->RegisterQuery(Select().ReadWrite<FTestColumnInt>().Compile());

				TedsInterface->RunQuery(Query, CreateDirectQueryCallbackBinding(
					[this](IDirectQueryContext& Context, RowHandle Row, FTestColumnInt& IntColumn)
					{
						PushReentrantCommandOnce(Context);
					}));

				TestEqual(TEXT("Commands pushed by the direct query"), ReentrantCommandPushCount, 1);
				TestEqual(TEXT("Executions of the command pushed by the direct query"), ReentrantCommandExecutionCount, 1);
			});

			LatentIt("Processor: a command that calls back into TEDS should run exactly once", EAsyncExecution::TaskGraphMainTick,
				[this](const FDoneDelegate Done)
			{
				Query = TedsInterface->RegisterQuery(
					Select(
						TEXT("Push a command that calls back into TEDS"),
						FProcessor(EQueryTickPhase::PrePhysics, TedsInterface->GetQueryTickGroupName(EQueryTickGroups::Update))
						.SetExecutionMode(EExecutionMode::GameThread),
						[this](IQueryContext& Context, RowHandle Row, FTestColumnInt& IntColumn)
						{
							PushReentrantCommandOnce(Context);
						})
					.Compile());

				// A freshly registered processor takes an unspecified number of frames to start running, and a
				// regression could re-execute the command on a later flush, so tick out the full budget before
				// checking. That also turns a processor that never runs into a failure rather than a hang.
				ProcessorTestTickerHandle = FTSTicker::GetCoreTicker().AddTicker(
					FTickerDelegate::CreateLambda([this, Done](float)
					{
						--ProcessorTestFramesRemaining;
						if (ProcessorTestFramesRemaining > 0)
						{
							return true;
						}

						TestEqual(TEXT("Commands pushed by the processor"), ReentrantCommandPushCount, 1);
						TestEqual(TEXT("Executions of the command pushed by the processor"), ReentrantCommandExecutionCount, 1);
						Done.Execute();
						return false;
					}),
					0.0f
				);
			});

			AfterEach([this]()
			{
				FTSTicker::RemoveTicker(ProcessorTestTickerHandle);
				ProcessorTestTickerHandle.Reset();
			});
		});

		AfterEach([this]()
		{
			Cleanup();
		});
	}
} // namespace UE::Editor::DataStorage::Tests

#endif // WITH_TESTS
