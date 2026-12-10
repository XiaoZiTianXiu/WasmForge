// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#define UBA_TOOLTIP_SELECTION_TEST_ENTRY FixtureSelectionMain
#include "TooltipSelectionRegression.cpp"

struct PlacementContext : SelectionContext
{
	POINT cursor{20, 20};
	u32 fills = 0, legacyHints = 0;
	POINT GetCursorClientPos() override { return cursor; }
	void FillRect(const RECT&, BrushHandle) override { ++fills; }
	void Text(int x, int y, StringView text, const RECT* clip) override
	{
		if (text.StartsWith(TCV("Show ")))
		{
			++legacyHints;
			Check(y >= cursor.y + 16, "legacy hover text stays below the pointer");
			Check(clip && clip->bottom <= size.cy, "legacy hover text stays in the viewport");
		}
		SelectionContext::Text(x, y, text, clip);
	}
};

int wmain()
{
	TestLogger logger; SelectionBackend backend; VisualizerConfig config(TC(""));
	Visualizer view(config, logger, backend); PlacementContext context;
	context.size = {600, 400}; view.m_clientWidth = 600; view.m_clientHeight = 400;
	view.UpdateDefaultFont(); view.UpdateProcessFont(); view.InitBrushes();
	TooltipReport report; report.diagnosticLayout = report.interactive = true;
	report.Add(TooltipReport::Title, TCV("Large hover report"));
	for (u32 i = 0; i < 80; ++i) report.Add(TooltipReport::Text, TCV("Diagnostic text that must not cover another hover target"));
	for (POINT cursor : {POINT{20, 10}, POINT{580, 220}, POINT{20, 300}, POINT{580, 390}})
	{
		view.ClearTooltipInteraction(); view.m_selectionPinned = false;
		context.cursor = cursor; context.fills = 0;
		view.PaintTooltipReport(context, report);
		auto bounds = view.m_tooltipBounds;
		if (bounds.right > bounds.left)
		{
			Check(bounds.top >= cursor.y + 16, "unpinned report never flips above its hover point");
			Check(bounds.bottom <= context.size.cy - 8, "unpinned report is shortened to the space below the pointer");
			Check(bounds.left >= 8 && bounds.right <= context.size.cx - 8, "right-edge hover retains horizontal clamping");
		}
		else Check(!context.fills && !view.m_tooltipTextReport && !view.m_tooltipLayoutPending, "insufficient room hides the preview and does not retain interaction or repaint work");
	}
	context.cursor = {20, 300}; view.PaintTooltipReport(context, report);
	int previewHeight = view.m_tooltipBounds.bottom - view.m_tooltipBounds.top;
	Check(previewHeight > 0, "there is a usable shortened preview near the bottom");
	view.m_selectionPinned = true; view.m_tooltipAnchor = context.cursor;
	view.PaintTooltipReport(context, report);
	Check(view.m_tooltipBounds.bottom - view.m_tooltipBounds.top > previewHeight, "pinning permits the full-sized scrollable card");
	Check(view.m_tooltipBounds.top < context.cursor.y && view.m_tooltipScrollMax > 0, "only a pinned card may move upward to fit");

	TooltipReport pending; pending.incrementalLayout = pending.diagnosticLayout = pending.interactive = true;
	TString longText; longText.resize(100000); for (size_t i = 0; i < longText.size(); ++i) longText[i] = 'a';
	pending.Add(TooltipReport::Text, longText);
	view.ClearTooltipInteraction(); view.m_selectionPinned = false; context.cursor = {20, 300};
	view.PaintTooltipReport(context, pending);
	Check(pending.layoutProgress.pending && view.m_tooltipLayoutPending, "preparation is sliced while a preview can be displayed");
	Check(view.m_tooltipBounds.top >= context.cursor.y + 16 && view.m_tooltipBounds.bottom <= 392, "preparation placeholder obeys the hover rule too");
	context.cursor = {20, 390}; context.fills = 0;
	view.PaintTooltipReport(context, pending);
	Check(!context.fills && !view.m_tooltipLayoutPending && view.m_tooltipBounds.right == 0, "hidden bottom-edge preparation never spins a repaint loop");
	view.m_selectionPinned = true; view.m_tooltipAnchor = context.cursor;
	for (u32 slices = 0; pending.layoutProgress.pending; ++slices)
	{
		Check(slices < 1000, "pinning resumes suspended preparation");
		view.PaintTooltipReport(context, pending);
	}
	Check(pending.copyText == longText, "preview clipping does not truncate the full pinned report");

	view.ClearTooltipInteraction(); view.m_selectionPinned = false;
	view.m_traceView.sessions.emplace_back().name = TC("Local");
	view.m_traceView.version = TraceVersion; view.m_traceView.frequency = GetFrequency(); view.m_traceView.finished = true;
	view.m_popupFont = view.m_tooltipFont; view.m_buttonSelected = 0;
	context.cursor = {20, 300}; context.legacyHints = 0;
	view.PaintAll(context, {0, 0, 600, 400});
	Check(context.legacyHints == 1, "legacy layer-button hover is still displayed below the pointer");
	context.cursor = {20, 390}; context.legacyHints = 0;
	view.PaintAll(context, {0, 0, 600, 400});
	Check(context.legacyHints == 0, "legacy hover hides rather than flipping above the bottom-edge pointer");
	puts("Tooltip placement regression passed: below-pointer previews, bottom-edge suppression, pinned expansion, preparation and legacy hints");
	return 0;
}
