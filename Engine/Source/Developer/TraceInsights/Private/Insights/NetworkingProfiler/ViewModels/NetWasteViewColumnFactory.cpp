// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "NetWasteViewColumnFactory.h"

// TraceInsightsCore
#include "InsightsCore/Table/ViewModels/TableCellValueFormatter.h"
#include "InsightsCore/Table/ViewModels/TableCellValueGetter.h"
#include "InsightsCore/Table/ViewModels/TableCellValueSorter.h"

// TraceInsights
#include "Insights/NetworkingProfiler/ViewModels/NetWasteNode.h"

#define LOCTEXT_NAMESPACE "UE::Insights::NetworkingProfiler::SNetworkWasteView"

namespace UE::Insights::NetworkingProfiler
{

const FName FNetWasteViewColumns::NameColumnID(TEXT("Name"));
const FName FNetWasteViewColumns::PollCountColumnID(TEXT("Polled"));
const FName FNetWasteViewColumns::PollWasteCountColumnID(TEXT("PollWaste"));
const FName FNetWasteViewColumns::PollWastePctColumnID(TEXT("PollWastePct"));
const FName FNetWasteViewColumns::WriteCountColumnID(TEXT("Written"));
const FName FNetWasteViewColumns::WriteWasteCountColumnID(TEXT("WriteWaste"));
const FName FNetWasteViewColumns::SendWastePctColumnID(TEXT("SendWastePct"));
const FName FNetWasteViewColumns::WriteBytesColumnID(TEXT("Bytes"));
const FName FNetWasteViewColumns::WriteWasteBytesColumnID(TEXT("BytesWasted"));
const FName FNetWasteViewColumns::BandwidthWastePctColumnID(TEXT("BandwidthWastePct"));

namespace Private
{
	// N/A rows (zero denominator) sort below all real percentages so descending sort pushes them
	// to the bottom rather than tying with genuine 0% rows.
	int64 PermilleFromCounts(uint64 Waste, uint64 Total)
	{
		if (Total == 0)
		{
			return TNumericLimits<int64>::Min();
		}
		return static_cast<int64>((static_cast<double>(Waste) * 1000.0) / static_cast<double>(Total));
	}

	template <typename TGetter, typename TFormatter>
	TSharedRef<FTableColumn> MakeCountColumn(
		const FName& ColumnId,
		const FText& ShortName,
		const FText& TitleName,
		const FText& Description,
		float InitialWidth,
		bool bShouldBeVisible)
	{
		TSharedRef<FTableColumn> ColumnRef = MakeShared<FTableColumn>(ColumnId);
		FTableColumn& Column = *ColumnRef;

		Column.SetShortName(ShortName);
		Column.SetTitleName(TitleName);
		Column.SetDescription(Description);

		ETableColumnFlags Flags = ETableColumnFlags::CanBeHidden | ETableColumnFlags::CanBeFiltered;
		if (bShouldBeVisible)
		{
			Flags |= ETableColumnFlags::ShouldBeVisible;
		}
		Column.SetFlags(Flags);

		Column.SetHorizontalAlignment(HAlign_Right);
		Column.SetInitialWidth(InitialWidth);
		Column.SetDataType(ETableCellDataType::Int64);

		Column.SetValueGetter(MakeShared<TGetter>());
		Column.SetValueFormatter(MakeShared<TFormatter>());
		Column.SetValueSorter(MakeShared<FSorterByInt64Value>(ColumnRef));

		return ColumnRef;
	}
}

void FNetWasteViewColumnFactory::CreateNetWasteViewColumns(TArray<TSharedRef<FTableColumn>>& Columns)
{
	Columns.Reset();
	Columns.Add(CreateNameColumn());
	Columns.Add(CreatePollCountColumn());
	Columns.Add(CreatePollWasteCountColumn());
	Columns.Add(CreatePollWastePctColumn());
	Columns.Add(CreateWriteCountColumn());
	Columns.Add(CreateWriteWasteCountColumn());
	Columns.Add(CreateSendWastePctColumn());
	Columns.Add(CreateWriteBytesColumn());
	Columns.Add(CreateWriteWasteBytesColumn());
	Columns.Add(CreateBandwidthWastePctColumn());
}

TSharedRef<FTableColumn> FNetWasteViewColumnFactory::CreateNameColumn()
{
	TSharedRef<FTableColumn> ColumnRef = MakeShared<FTableColumn>(FNetWasteViewColumns::NameColumnID);
	FTableColumn& Column = *ColumnRef;

	Column.SetShortName(LOCTEXT("Name_ColumnName", "Type"));
	Column.SetTitleName(LOCTEXT("Name_ColumnTitle", "Replicated Type"));
	Column.SetDescription(LOCTEXT("Name_ColumnDesc", "Type-stats category. Each row aggregates all UClasses sharing the same TypeStatsName tag in BridgeConfig (e.g. 'Vehicles' covers many vehicle classes). Untagged classes go into 'Undefined'."));

	Column.SetFlags(ETableColumnFlags::ShouldBeVisible | ETableColumnFlags::CanBeFiltered | ETableColumnFlags::IsHierarchy);
	Column.SetHorizontalAlignment(HAlign_Left);
	Column.SetInitialWidth(150.0f);
	Column.SetMinWidth(42.0f);
	Column.SetDataType(ETableCellDataType::Text);

	Column.SetValueGetter(MakeShared<FDisplayNameValueGetter>());
	Column.SetValueFormatter(MakeShared<FTextValueFormatter>());
	Column.SetValueSorter(MakeShared<FSorterByName>(ColumnRef));

	return ColumnRef;
}

class FPollCountValueGetter : public FTableCellValueGetter
{
public:
	virtual const TOptional<FTableCellValue> GetValue(const FTableColumn& Column, const FBaseTreeNode& Node) const override
	{ return TOptional<FTableCellValue>(FTableCellValue(static_cast<int64>(static_cast<const FNetWasteNode&>(Node).GetAggregatedStats().PollCount))); }
};
class FPollCountFormatter : public FTableCellValueFormatter
{
public:
	virtual FText FormatValue(const FTableColumn& Column, const FBaseTreeNode& Node) const override
	{ return static_cast<const FNetWasteNode&>(Node).GetTextForPollCount(); }
};
TSharedRef<FTableColumn> FNetWasteViewColumnFactory::CreatePollCountColumn()
{
	return Private::MakeCountColumn<FPollCountValueGetter, FPollCountFormatter>(
		FNetWasteViewColumns::PollCountColumnID,
		LOCTEXT("PollCount_ColumnName", "Polled"),
		LOCTEXT("PollCount_ColumnTitle", "Polled Objects"),
		LOCTEXT("PollCount_ColumnDesc", "Number of objects of this class that the replication system polled (considered for replication) in the selected range."),
		CountColumnInitialWidth, false);
}

class FPollWasteCountValueGetter : public FTableCellValueGetter
{
public:
	virtual const TOptional<FTableCellValue> GetValue(const FTableColumn& Column, const FBaseTreeNode& Node) const override
	{ return TOptional<FTableCellValue>(FTableCellValue(static_cast<int64>(static_cast<const FNetWasteNode&>(Node).GetAggregatedStats().PollWasteCount))); }
};
class FPollWasteCountFormatter : public FTableCellValueFormatter
{
public:
	virtual FText FormatValue(const FTableColumn& Column, const FBaseTreeNode& Node) const override
	{ return static_cast<const FNetWasteNode&>(Node).GetTextForPollWasteCount(); }
};
TSharedRef<FTableColumn> FNetWasteViewColumnFactory::CreatePollWasteCountColumn()
{
	return Private::MakeCountColumn<FPollWasteCountValueGetter, FPollWasteCountFormatter>(
		FNetWasteViewColumns::PollWasteCountColumnID,
		LOCTEXT("PollWaste_ColumnName", "Wasted Polls"),
		LOCTEXT("PollWaste_ColumnTitle", "Wasted Polls"),
		LOCTEXT("PollWaste_ColumnDesc", "Polled objects that produced no replication this frame (no dirty state to send). High counts indicate CPU spent polling classes that rarely change."),
		CountColumnInitialWidth, false);
}

class FPollWastePctValueGetter : public FTableCellValueGetter
{
public:
	virtual const TOptional<FTableCellValue> GetValue(const FTableColumn& Column, const FBaseTreeNode& Node) const override
	{
		const auto& S = static_cast<const FNetWasteNode&>(Node).GetAggregatedStats();
		return TOptional<FTableCellValue>(FTableCellValue(Private::PermilleFromCounts(S.PollWasteCount, S.PollCount)));
	}
};
class FPollWastePctFormatter : public FTableCellValueFormatter
{
public:
	virtual FText FormatValue(const FTableColumn& Column, const FBaseTreeNode& Node) const override
	{ return static_cast<const FNetWasteNode&>(Node).GetTextForPollWastePct(); }
};
TSharedRef<FTableColumn> FNetWasteViewColumnFactory::CreatePollWastePctColumn()
{
	return Private::MakeCountColumn<FPollWastePctValueGetter, FPollWastePctFormatter>(
		FNetWasteViewColumns::PollWastePctColumnID,
		LOCTEXT("PollWastePct_ColumnName", "Poll Waste %"),
		LOCTEXT("PollWastePct_ColumnTitle", "Poll Waste %"),
		LOCTEXT("PollWastePct_ColumnDesc",
			"Wasted Polls / Polled. Object was dirty-checked but had nothing to replicate — wasted CPU. "
			"For push-based classes, high % means spurious MARK_PROPERTY_DIRTY with no actual state change. Shows N/A when there were no polls."),
		PercentColumnInitialWidth, true);
}

class FWriteCountValueGetter : public FTableCellValueGetter
{
public:
	virtual const TOptional<FTableCellValue> GetValue(const FTableColumn& Column, const FBaseTreeNode& Node) const override
	{ return TOptional<FTableCellValue>(FTableCellValue(static_cast<int64>(static_cast<const FNetWasteNode&>(Node).GetAggregatedStats().WriteCount))); }
};
class FWriteCountFormatter : public FTableCellValueFormatter
{
public:
	virtual FText FormatValue(const FTableColumn& Column, const FBaseTreeNode& Node) const override
	{ return static_cast<const FNetWasteNode&>(Node).GetTextForWriteCount(); }
};
TSharedRef<FTableColumn> FNetWasteViewColumnFactory::CreateWriteCountColumn()
{
	return Private::MakeCountColumn<FWriteCountValueGetter, FWriteCountFormatter>(
		FNetWasteViewColumns::WriteCountColumnID,
		LOCTEXT("WriteCount_ColumnName", "Written"),
		LOCTEXT("WriteCount_ColumnTitle", "Objects Written"),
		LOCTEXT("WriteCount_ColumnDesc", "Number of objects of this class whose state was serialized into a packet for sending."),
		CountColumnInitialWidth, false);
}

class FWriteWasteCountValueGetter : public FTableCellValueGetter
{
public:
	virtual const TOptional<FTableCellValue> GetValue(const FTableColumn& Column, const FBaseTreeNode& Node) const override
	{ return TOptional<FTableCellValue>(FTableCellValue(static_cast<int64>(static_cast<const FNetWasteNode&>(Node).GetAggregatedStats().WriteWasteCount))); }
};
class FWriteWasteCountFormatter : public FTableCellValueFormatter
{
public:
	virtual FText FormatValue(const FTableColumn& Column, const FBaseTreeNode& Node) const override
	{ return static_cast<const FNetWasteNode&>(Node).GetTextForWriteWasteCount(); }
};
TSharedRef<FTableColumn> FNetWasteViewColumnFactory::CreateWriteWasteCountColumn()
{
	return Private::MakeCountColumn<FWriteWasteCountValueGetter, FWriteWasteCountFormatter>(
		FNetWasteViewColumns::WriteWasteCountColumnID,
		LOCTEXT("WriteWaste_ColumnName", "Wasted Writes"),
		LOCTEXT("WriteWaste_ColumnTitle", "Wasted Writes"),
		LOCTEXT("WriteWaste_ColumnDesc", "Number of object writes that were serialized but never sent (packet over budget, replication priority churn, etc.). Counts objects, not bytes."),
		CountColumnInitialWidth, false);
}

class FSendWastePctValueGetter : public FTableCellValueGetter
{
public:
	virtual const TOptional<FTableCellValue> GetValue(const FTableColumn& Column, const FBaseTreeNode& Node) const override
	{
		const auto& S = static_cast<const FNetWasteNode&>(Node).GetAggregatedStats();
		return TOptional<FTableCellValue>(FTableCellValue(Private::PermilleFromCounts(S.WriteWasteCount, S.WriteCount)));
	}
};
class FSendWastePctFormatter : public FTableCellValueFormatter
{
public:
	virtual FText FormatValue(const FTableColumn& Column, const FBaseTreeNode& Node) const override
	{ return static_cast<const FNetWasteNode&>(Node).GetTextForSendWastePct(); }
};
TSharedRef<FTableColumn> FNetWasteViewColumnFactory::CreateSendWastePctColumn()
{
	return Private::MakeCountColumn<FSendWastePctValueGetter, FSendWastePctFormatter>(
		FNetWasteViewColumns::SendWastePctColumnID,
		LOCTEXT("SendWastePct_ColumnName", "Send Waste %"),
		LOCTEXT("SendWastePct_ColumnTitle", "Send Waste %"),
		LOCTEXT("SendWastePct_ColumnDesc",
			"Wasted Writes / Written. Counts failed serialization attempts by object, not by byte cost. \n"
			"High Send Waste % with low Bandwidth Waste % indicates many small objects failing (scheduling / priority). \n"
			"Both high indicates large objects failing frequently. \n"
			"Shows N/A when there were no writes."),
		PercentColumnInitialWidth, true);
}

class FWriteBytesValueGetter : public FTableCellValueGetter
{
public:
	virtual const TOptional<FTableCellValue> GetValue(const FTableColumn& Column, const FBaseTreeNode& Node) const override
	{
		const auto& S = static_cast<const FNetWasteNode&>(Node).GetAggregatedStats();
		return TOptional<FTableCellValue>(FTableCellValue(static_cast<int64>((S.WriteBits + 7U) / 8U)));
	}
};
class FWriteBytesFormatter : public FTableCellValueFormatter
{
public:
	virtual FText FormatValue(const FTableColumn& Column, const FBaseTreeNode& Node) const override
	{ return static_cast<const FNetWasteNode&>(Node).GetTextForWriteBytes(); }
};
TSharedRef<FTableColumn> FNetWasteViewColumnFactory::CreateWriteBytesColumn()
{
	return Private::MakeCountColumn<FWriteBytesValueGetter, FWriteBytesFormatter>(
		FNetWasteViewColumns::WriteBytesColumnID,
		LOCTEXT("WriteBytes_ColumnName", "Bytes Written"),
		LOCTEXT("WriteBytes_ColumnTitle", "Bytes Written"),
		LOCTEXT("WriteBytes_ColumnDesc", "Total bytes serialized for this class in the selected range."),
		BytesColumnInitialWidth, true);
}

class FWriteWasteBytesValueGetter : public FTableCellValueGetter
{
public:
	virtual const TOptional<FTableCellValue> GetValue(const FTableColumn& Column, const FBaseTreeNode& Node) const override
	{
		const auto& S = static_cast<const FNetWasteNode&>(Node).GetAggregatedStats();
		return TOptional<FTableCellValue>(FTableCellValue(static_cast<int64>((S.WriteWasteBits + 7U) / 8U)));
	}
};
class FWriteWasteBytesFormatter : public FTableCellValueFormatter
{
public:
	virtual FText FormatValue(const FTableColumn& Column, const FBaseTreeNode& Node) const override
	{ return static_cast<const FNetWasteNode&>(Node).GetTextForWriteWasteBytes(); }
};
TSharedRef<FTableColumn> FNetWasteViewColumnFactory::CreateWriteWasteBytesColumn()
{
	return Private::MakeCountColumn<FWriteWasteBytesValueGetter, FWriteWasteBytesFormatter>(
		FNetWasteViewColumns::WriteWasteBytesColumnID,
		LOCTEXT("WriteWasteBytes_ColumnName", "Bytes Wasted"),
		LOCTEXT("WriteWasteBytes_ColumnTitle", "Bytes Wasted"),
		LOCTEXT("WriteWasteBytes_ColumnDesc",
			"Bytes serialized into the write buffer across all failed write attempts — fully packed then discarded when the packet overflowed or a sub-object failed."),
		BytesColumnInitialWidth, false);
}

class FBandwidthWastePctValueGetter : public FTableCellValueGetter
{
public:
	virtual const TOptional<FTableCellValue> GetValue(const FTableColumn& Column, const FBaseTreeNode& Node) const override
	{
		const auto& S = static_cast<const FNetWasteNode&>(Node).GetAggregatedStats();
		return TOptional<FTableCellValue>(FTableCellValue(Private::PermilleFromCounts(S.WriteWasteBits, S.WriteBits)));
	}
};
class FBandwidthWastePctFormatter : public FTableCellValueFormatter
{
public:
	virtual FText FormatValue(const FTableColumn& Column, const FBaseTreeNode& Node) const override
	{ return static_cast<const FNetWasteNode&>(Node).GetTextForBandwidthWastePct(); }
};
TSharedRef<FTableColumn> FNetWasteViewColumnFactory::CreateBandwidthWastePctColumn()
{
	return Private::MakeCountColumn<FBandwidthWastePctValueGetter, FBandwidthWastePctFormatter>(
		FNetWasteViewColumns::BandwidthWastePctColumnID,
		LOCTEXT("BandwidthWastePct_ColumnName", "Bandwidth Waste %"),
		LOCTEXT("BandwidthWastePct_ColumnTitle", "Bandwidth Waste %"),
		LOCTEXT("BandwidthWastePct_ColumnDesc",
			"Wasted Bytes / Total Bytes Serialized. Measures the cost of failures weighted by size. \n"
			"Low Send Waste % but High Bandwidth % indicates rare, expensive failures (object too large). \n"
			"Both high indicates large objects failing repeatedly. \n"
			"Shows N/A when there were no writes."),
		PercentColumnInitialWidth, true);
}

} // namespace UE::Insights::NetworkingProfiler

#undef LOCTEXT_NAMESPACE
