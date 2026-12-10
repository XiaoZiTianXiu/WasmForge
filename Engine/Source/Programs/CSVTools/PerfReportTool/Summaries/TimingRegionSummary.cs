// Copyright Epic Games, Inc. All Rights Reserved.

using CSVStats;
using PerfReportTool;
using System;
using System.Collections.Generic;
using System.Xml.Linq;
using System.Linq;

namespace PerfSummaries
{
	class TimingRegionSummary : Summary
	{

		class RegionFilterInfo
		{
			public RegionFilterInfo(XElement element, XmlVariableMappings vars, int indexIn)
			{
				pattern = element.GetRequiredAttribute<string>("pattern");
				busyTimeMetric = element.GetSafeAttribute<string>("busyTimeMetric");
				hidePrefix = element.GetSafeAttribute<string>("hidePrefix");
				trackDisplayThreshold = element.GetSafeAttribute<int>("trackDisplayThreshold", 1);
				index = indexIn;
			}
			public string pattern;
			public string busyTimeMetric = null;
			public string hidePrefix = null;
			public int index = 0;
			public int trackDisplayThreshold = 0;
		}
		public TimingRegionSummary(XElement element, XmlVariableMappings vars, string baseXmlDirectory)
		{
			ReadStatsFromXML(element, vars);
			if (stats.Count != 0)
			{
				throw new Exception("<stats> element is not supported");
			}
			title = element.GetRequiredAttribute<string>(vars, "title");
			beginEventName = element.GetSafeAttribute<string>(vars, "beginEvent");
			string beginRegionName = element.GetSafeAttribute<string>(vars, "beginRegion");
			if (beginRegionName != null)
			{
				if (beginEventName != null)
				{
					throw new Exception("Timing region summary has both beginEvent and beginRegion defined!");
				}
				beginEventName = $"Region: {beginRegionName} - Begin";
			}

			endEventName = element.GetSafeAttribute<string>(vars, "endEvent");
			string endRegionName = element.GetSafeAttribute<string>(vars, "endRegion");
			if (endRegionName != null)
			{
				if ( endEventName != null)
				{
					throw new Exception("Timing region summary has both endEvent and endRegion defined!");
				}
				endEventName = $"Region: {endRegionName} - End";
			}

			bShowTimingTable = element.GetSafeAttribute<bool>(vars, "showTimingTable", true);
			bShowFrameMarkers = element.GetSafeAttribute<bool>(vars, "showFrameMarkers", false);
			bFindLast = element.GetSafeAttribute<bool>(vars, "findLast", false);

			metricPrefix = element.GetSafeAttribute<string>(vars, "metricPrefix");
			foreach (XElement regionFilterXml in element.Elements("regionFilter"))
			{
				RegionFilterInfo filterInfo = new RegionFilterInfo(regionFilterXml, vars, regionFilters.Count);
				regionFilters.Add(filterInfo);
			}
		}
		public TimingRegionSummary() { }

		public override string GetName() { return "timingregion"; }

		enum ERangeType
		{
			Before,
			Inside,
			After
		}

		class RegionEvent
		{
			public static RegionEvent TryCreateFromCsvEvent(CsvEvent csvEvent) 
			{
				const string regionPrefix = "Region: ";
				if (!csvEvent.Name.StartsWith(regionPrefix))
				{
					return null;
				}
				const string beginSuffix = " - Begin";
				const string endSuffix = " - End";
				RegionEvent regionEvent = new RegionEvent();
				string name = csvEvent.Name.Substring(regionPrefix.Length);
				if (name.EndsWith(beginSuffix))
				{
					regionEvent.name = name.Substring(0, name.Length - beginSuffix.Length);
					regionEvent.bBegin = true;
				}
				else if (name.EndsWith(endSuffix))
				{
					regionEvent.name = name.Substring(0, name.Length - endSuffix.Length);
					regionEvent.bBegin = false;
				}
				else
				{
					// No begin or end
					return null;
				}

				// Read the category if there is one
				int slashIndex = regionEvent.name.IndexOf('/');
				if (slashIndex != -1)
				{
					regionEvent.category = regionEvent.name.Substring(0, slashIndex);
					regionEvent.name = regionEvent.name.Substring(slashIndex+1);
				}
				else
				{
					// Can't have null as the category since we use it as a dictionary key
					regionEvent.category = "";
				}
				regionEvent.timestamp = csvEvent.Timestamp;
				regionEvent.frameNumber = csvEvent.Frame;
				return regionEvent;
			}

			public double GetPairDuration()
			{ 
				if (otherEvent == null)
				{
					return 0.0;
				}
				return Math.Abs(timestamp - otherEvent.timestamp);
			}

			public string GetFullName()
			{
				if (category == "")
				{
					return name;
				}
				return category + "/" + name;
			}

			public RegionEvent CreateTruncatedPairEvent(double startTime, double endTime)
			{
				// If this is an end event, make sure it's the last one before any begin events
				RegionEvent newEvent = new RegionEvent();
				newEvent.bBegin = !bBegin;
				newEvent.name = name;
				newEvent.category = category;
				newEvent.frameNumber = -1;
				newEvent.timestamp = bBegin ? endTime : startTime;
				newEvent.otherEvent = this;
				newEvent.rangeType = bBegin ? ERangeType.After : ERangeType.Before;
				newEvent.filterInfo = filterInfo;
				otherEvent = newEvent;
				return newEvent;
			}

			public string category;
			public string name;
			public int frameNumber = -1;
			public bool bBegin;
			public double timestamp;
			public RegionEvent otherEvent;
			public RegionFilterInfo filterInfo;
			public ERangeType rangeType = ERangeType.Inside;
		}

		bool TryGetRegionFilterInfo(RegionEvent regionEvent, out RegionFilterInfo outRegionFilterInfo)
		{
			outRegionFilterInfo = null;
			foreach (RegionFilterInfo filterInfo in regionFilters)
			{
				if (CsvStats.DoesSearchStringMatch(regionEvent.GetFullName(), filterInfo.pattern))
				{
					outRegionFilterInfo = filterInfo;
					return true;
				}
			}
			return false;
		}



		List<RegionEvent> GetRegionEvents(CsvStats csvStats, double startTime, double endTime)
		{
			// Find the region events
			List<RegionEvent> allRegionEvents = new List<RegionEvent>();

			// Make sure the events are sorted by timestamp. Note: We need a stable sort here, so we use Linq Orderby
			List<CsvEvent> csvEvents = csvStats.Events.OrderBy(e => e.Timestamp).ToList();
			foreach (CsvEvent ev in csvEvents)
			{
				RegionEvent regionEvent = RegionEvent.TryCreateFromCsvEvent(ev);
				if (regionEvent != null && TryGetRegionFilterInfo(regionEvent, out regionEvent.filterInfo))
				{
					// Detect and clamp out of range events
					if (ev.Timestamp < startTime)
					{
						regionEvent.rangeType = ERangeType.Before;
					}
					else if (ev.Timestamp > endTime)
					{
						regionEvent.rangeType = ERangeType.After;
					}
					regionEvent.timestamp = Math.Clamp(ev.Timestamp, startTime, endTime);
					allRegionEvents.Add(regionEvent);
				}
			}

			// Split the events by name
			Dictionary<string, List<RegionEvent>> regionEventsByName = new Dictionary<string, List<RegionEvent>>();
			foreach (RegionEvent ev in allRegionEvents)
			{
				string key = ev.GetFullName();
				List<RegionEvent> regionEventList;
				if (!regionEventsByName.TryGetValue(key, out regionEventList))
				{
					regionEventList = new List<RegionEvent>();
					regionEventsByName[key] = regionEventList;
				}
				regionEventList.Add(ev);
			}

			List<RegionEvent> allFilteredRegionEvents = new List<RegionEvent>();
			// Spin through each region by name
			foreach (List<RegionEvent> regionList in regionEventsByName.Values)
			{
				// Compute the depth of every event, including orphan events which span the boundary
				int depth = 0;
				int minDepth = int.MaxValue;

				Dictionary<RegionEvent, int> regionEventDepth = new Dictionary<RegionEvent, int>();
				foreach (RegionEvent ev in regionList) 
				{
					if (ev.bBegin)
					{
						regionEventDepth[ev] = depth;
						minDepth = Math.Min(minDepth, depth);
						depth++;
					}
					else
					{
						depth--;
						minDepth = Math.Min(minDepth, depth);
						regionEventDepth[ev] = depth;
					}
				}

				// Cull everything not at min depth and pair the adjacent begin/end nodes
				List<RegionEvent> filteredEvents = new List<RegionEvent>();
				RegionEvent beginEvent = null;
				foreach (RegionEvent ev in regionList)
				{
					if (regionEventDepth[ev] == minDepth)
					{
						if (ev.bBegin)
						{
							beginEvent = ev;
						}
						else if (beginEvent != null)
						{
							ev.otherEvent = beginEvent;
							beginEvent.otherEvent = ev;
							beginEvent = null;
						}
						filteredEvents.Add(ev);
					}
				}

				// Detect orphan events at the start and end and add dummy events connecting to them
				if (filteredEvents.Count > 0)
				{
					if (filteredEvents.First().otherEvent == null)
					{
						filteredEvents.Insert(0, filteredEvents.First().CreateTruncatedPairEvent(startTime, endTime));
					}
					if (filteredEvents.Last().otherEvent == null)
					{
						filteredEvents.Add(filteredEvents.Last().CreateTruncatedPairEvent(startTime, endTime));
					}
				}
				allFilteredRegionEvents.AddRange(filteredEvents);
			}

			// Cull region events which are entirely outside the range on one side or the other or the duration is very close to zero
			List<RegionEvent> newRegionEvents = new List<RegionEvent>();
			foreach (RegionEvent ev in allFilteredRegionEvents)
			{
				if (ev.rangeType == ERangeType.Inside || ev.otherEvent.rangeType == ERangeType.Inside)
				{
					if ( ev.GetPairDuration() > 0.0001 )
					{
						newRegionEvents.Add(ev);
					}
				}
			}

			newRegionEvents = newRegionEvents.OrderBy(e => e.timestamp).ToList();
			return newRegionEvents;
		}

		class RegionEventTrack : IComparable<RegionEventTrack>
		{
			public RegionEventTrack(string inCategory, double inStartTime, double inEndTime, RegionFilterInfo inFilterInfo, double inTrackWidth, double inTrackHeight)
			{
				category = inCategory;
				startTime = inStartTime;
				endTime = inEndTime;
				filterInfo = inFilterInfo;
				filterIndex = filterInfo.index;
				trackWidth = inTrackWidth;
				trackHeight = inTrackHeight;
				innerTrackWidth = trackWidth - 25;
				double trackDuration = (endTime - startTime);
				regionDurationThreshold = (inFilterInfo.trackDisplayThreshold / innerTrackWidth ) * trackDuration;
			}
			public bool TryAddEvent(RegionEvent beginEvent)
			{
				if (beginEvent.category != category || beginEvent.filterInfo != filterInfo || beginEvent.timestamp < lastEventTime)
				{
					return false;
				}
				if (beginEvent.GetPairDuration() < regionDurationThreshold)
				{
					return false;
				}
				if (firstEventTime == double.MaxValue)
				{
					firstEventTime = beginEvent.timestamp;
				}
				lastEventTime = (beginEvent.otherEvent != null) ? beginEvent.otherEvent.timestamp : endTime;
				events.Add(beginEvent);
				return true;
			}

			static string SanitizeHtmlAttr(string s)
			{
				return s.Replace("&", "&amp;").Replace("'", "&#39;").Replace("<", "&lt;").Replace(">", "&gt;");
			}

			public void DrawBackgroundAndHeader(HtmlSection htmlSection, double xOffset, double fullWidth)
			{
				if (needsSeparatorAbove)
				{
					double lineY = yOffset - 1;
					htmlSection.WriteLine($"<line x1='0' y1='{lineY}' x2='{fullWidth}' y2='{lineY}' style='stroke:#808080;stroke-width:2' stroke-dasharray='5,5'/>");
				}
				if (isFirstInCategory)
				{
					htmlSection.WriteLine($"<text x='0' y='{yOffset + 14}' style='font-family:verdana;font-size:12px'>{category}</text>");
				}
				htmlSection.WriteLine($"<rect x='{xOffset}' y='{yOffset}' width='{innerTrackWidth}' height='{trackHeight}' style='fill:{backgroundColor}'/>");
			}

			public void DrawRegions(HtmlSection htmlSection, string trackIdPrefix, double xOffset, bool bShowFrameRange)
			{
				string textStyle = "font-family:verdana;font-size:12px";
				string arrowTextStyle = "font-family:verdana;font-size:18px";
				double trackDuration = endTime - startTime;
				double lastEventX = xOffset;
				RegionEvent lastEvent = null;
				int eventIndex = 0;
				foreach (RegionEvent beginEvent in events)
				{
					RegionEvent endEvent = beginEvent.otherEvent;
					double duration = endEvent.timestamp - beginEvent.timestamp;
					double t = beginEvent.timestamp - startTime;
					double x = Math.Round(xOffset + innerTrackWidth * t / trackDuration,0);
					double width = Math.Round(innerTrackWidth * duration / trackDuration,0);
					if (width < 3)
					{
						continue;
					}
					// Truncate the display name if required
					string displayName = beginEvent.name;
					if (filterInfo.hidePrefix != null && beginEvent.name.StartsWith(filterInfo.hidePrefix))
					{
						displayName = beginEvent.name.Substring(filterInfo.hidePrefix.Length);
					}

					string regionText = displayName + " - " + String.Format("{0:0.00}", duration) + "s";
					string style = "cursor:pointer;user-select:none;-webkit-user-select:none;fill:"+CsvStats.GetColorFromString(displayName, 80, 220)+";stroke-width:1;stroke:black";
					string titleStr = "<title>" + regionText + "</title>";

					double overlap = 0;
					if ( Math.Abs(lastEventX - x) < 0.001 && lastEventX > 0.0)
					{
						overlap = 1; // Overlap consecutive blocks to avoid double border lines
					}
					// Store data attributes (needed for the popup)
					string nameAttr = SanitizeHtmlAttr(beginEvent.name);
					string categoryAttr = SanitizeHtmlAttr(beginEvent.category);
					bool bTruncated = (beginEvent.rangeType == ERangeType.Before && beginEvent.timestamp > 0) || endEvent.rangeType == ERangeType.After;
					string durationAttr = duration.ToString("0.000") + "s" + (bTruncated ? " (truncated)" : "");
					string frameAttr = "";
					if (bShowFrameRange && beginEvent.frameNumber >= 0 && endEvent.frameNumber >= 0)
					{
						frameAttr = beginEvent.frameNumber == endEvent.frameNumber
							? beginEvent.frameNumber.ToString()
							: beginEvent.frameNumber + "-" + endEvent.frameNumber;
					}

					double rectX = x - overlap;
					double rectWidth = width + overlap;
					string clipId = trackIdPrefix + "_" + eventIndex;
					htmlSection.WriteLine($"<clipPath id='{clipId}'><rect x='{rectX}' y='{yOffset}' width='{rectWidth}' height='{trackHeight}'/></clipPath>");
					htmlSection.WriteLine($"<rect class='timing-region-rect' data-trn='{nameAttr}' data-trc='{categoryAttr}' data-trd='{durationAttr}' data-trf='{frameAttr}' x='{rectX}' y='{yOffset}' width='{rectWidth}' height='{trackHeight}' style='{style}'>");
					htmlSection.WriteLine(titleStr+"</rect>");
					if (width > 20)
					{
						htmlSection.WriteLine($"<text x='{x + 3}' y='{yOffset + 15}' style='{textStyle}' clip-path='url(#{clipId})' pointer-events='none'>{titleStr + regionText}</text>");
					}
					lastEventX = x + width;
					lastEvent = endEvent;
					eventIndex++;
				}

				// Draw left and right arrows to indicate regions which exceed the track
				if (lastEvent != null && lastEvent.rangeType == ERangeType.After)
				{
					htmlSection.WriteLine($"<text x='{xOffset + innerTrackWidth + 5}' y='{yOffset + 15}' style='{arrowTextStyle}' pointer-events='none'>&#8680;</text>");
				}
				RegionEvent firstEvent = events.Count == 0 ? null : events[0];
				if (firstEvent != null && firstEvent.rangeType == ERangeType.Before && firstEvent.timestamp > 0)
				{
					htmlSection.WriteLine($"<text x='{xOffset - 20}' y='{yOffset + 15}' style='{arrowTextStyle}' pointer-events='none'>&#8678;</text>");
				}


			}

			public int CompareTo(RegionEventTrack other)
			{
				int filterIndexCompare = filterIndex.CompareTo(other.filterIndex);
				if (filterIndexCompare != 0)
				{
					return filterIndexCompare;
				}
				return firstEventTime.CompareTo(other.firstEventTime);
			}

			public string category;
			public int filterIndex;
			public double lastEventTime;
			public double firstEventTime = double.MaxValue;
			public List<RegionEvent> events = new List<RegionEvent>();
			public double startTime;
			public double endTime;
			public double trackWidth;
			public double innerTrackWidth;
			public double trackHeight;
			public double regionDurationThreshold;
			public RegionFilterInfo filterInfo;

			// Layout state, populated by ComputeTrackLayout
			public double yOffset;
			public string backgroundColor;
			public bool isFirstInCategory;
			public bool needsSeparatorAbove;
		}

		// Returns the total height of the laid-out tracks, including 2px gaps between category groups.
		static double ComputeTrackLayout(List<RegionEventTrack> tracks)
		{
			double y = 0;
			string prevCategory = null;
			for (int i = 0; i < tracks.Count; i++)
			{
				RegionEventTrack track = tracks[i];
				bool categoryChanged = prevCategory != track.category;
				if (categoryChanged && prevCategory != null)
				{
					y += 2;
				}
				track.yOffset = y;
				track.backgroundColor = i % 2 == 0 ? "#e0e0e0" : "#f0f0f0";
				track.isFirstInCategory = categoryChanged;
				track.needsSeparatorAbove = categoryChanged && prevCategory != null;
				prevCategory = track.category;
				y += 20;
			}
			return y;
		}

		// Marker overlaid on the timing region tracks. Currently produced from frametime samples;
		class TrackMarker
		{
			public double timestamp;
			public string label;
		}

		static List<TrackMarker> ComputeFrameMarkers(StatSamples frameTimeStat, double startTime, double endTime)
		{
			List<TrackMarker> markers = new List<TrackMarker>();
			double accumTime = 0;
			List<float> samples = frameTimeStat.samples;
			for (int i = 0; i < samples.Count; i++)
			{
				if (accumTime > endTime)
				{
					break;
				}
				if (accumTime >= startTime)
				{
					markers.Add(new TrackMarker { timestamp = accumTime, label = i.ToString() });
				}
				accumTime += samples[i] / 1000.0;
			}
			return markers;
		}

		// Pick the smallest "nice" stride so that the average pixel spacing between strided markers >= minPixelSpacing.
		static int PickMarkerStride(int markerCount, double availablePixels, double minPixelSpacing)
		{
			if (markerCount <= 1 || availablePixels <= 0)
			{
				return 1;
			}
			int[] niceStrides = { 1, 2, 5, 10, 20, 50, 100, 200, 500, 1000, 2000, 5000, 10000, 20000, 50000 };
			double avgPixelsPerMarker = availablePixels / markerCount;
			foreach (int stride in niceStrides)
			{
				if (avgPixelsPerMarker * stride >= minPixelSpacing)
				{
					return stride;
				}
			}
			return niceStrides[niceStrides.Length - 1];
		}

		static void DrawMarkers(HtmlSection htmlSection, List<TrackMarker> markers, double xOffset, double innerTrackWidth, double startTime, double endTime, double topY, double bottomY, double labelY)
		{
			if (markers.Count == 0)
			{
				return;
			}
			double trackDuration = endTime - startTime;
			const double fontSize = 11.0;
			string textStyle = $"font-family:verdana;font-size:{fontSize}px;fill:#404040";
			string labeledLineStyle = "stroke:#606060;stroke-width:1";
			string unlabeledLineStyle = "stroke:#c0c0c0;stroke-width:1";
			// Verdana digits at this size are ~0.7 * fontSize wide. Add a gap so adjacent labels don't touch.
			int maxDigits = markers[markers.Count - 1].label.Length;
			double minLabelSpacing = maxDigits * fontSize * 0.7 + 6.0;
			int stride = PickMarkerStride(markers.Count, innerTrackWidth, 10.0);
			double lastLabelX = double.NegativeInfinity;
			double lastLineX = double.NegativeInfinity;
			for (int i = 0; i < markers.Count; i += stride)
			{
				double t = markers[i].timestamp - startTime;
				double x = Math.Round(xOffset + innerTrackWidth * t / trackDuration, 0);
				bool labeled = x - lastLabelX >= minLabelSpacing;
				if (!labeled && x - lastLineX < 1)
				{
					continue;
				}
				string lineStyle = labeled ? labeledLineStyle : unlabeledLineStyle;
				htmlSection.WriteLine($"<line x1='{x}' y1='{topY}' x2='{x}' y2='{bottomY}' style='{lineStyle}' stroke-dasharray='2,3'/>");
				lastLineX = x;
				if (labeled)
				{
					htmlSection.WriteLine($"<text x='{x}' y='{labelY}' text-anchor='middle' style='{textStyle}' pointer-events='none'>{markers[i].label}</text>");
					lastLabelX = x;
				}
			}
		}

		public override HtmlSection WriteSummaryData(bool bWriteHtml, CsvStats csvStats, CsvStats csvStatsUnstripped, bool bWriteSummaryCsv, SummaryTableRowData rowData, string htmlFileName)
		{
			HtmlSection htmlSection = null;

			StatSamples frameTimeStat = csvStatsUnstripped.GetStat("frametime");
			if (frameTimeStat == null)
			{
				throw new Exception("TimingRegion summary requires a frametime stat");
			}

			Tuple<CsvEvent, CsvEvent> eventPair = csvStatsUnstripped.FindEventPair(beginEventName, endEventName, bFindLast);

			CsvEvent beginEvent = eventPair.Item1;
			double startTime = (beginEvent != null) ? beginEvent.Timestamp : 0.0;

			CsvEvent endEvent = eventPair.Item2;
			double endTime = (endEvent != null) ? endEvent.Timestamp : frameTimeStat.total / 1000.0;

			double totalDuration = endTime - startTime;
			if (totalDuration <= 0.0)
			{
				return null;
			}

			List<RegionEvent> regionEvents = GetRegionEvents(csvStatsUnstripped, startTime, endTime);
			if ( regionEvents.Count == 0 )
			{
				// No relevant events found
				return null;
			}

			// Output HTML
			if (bWriteHtml)
			{
				string sectionId = MakeSectionId(title);
				htmlSection = new HtmlSection(title, bStartCollapsed, sectionId);

				// Add popup javascript
				htmlSection.WriteLine(regionPopupJavascript);

				double imageWidth = 1425;
				double headerWidth = 150;
				double trackWidth = imageWidth - headerWidth;

				// Assign events to tracks
				List<RegionEventTrack> tracks = new List<RegionEventTrack>();
				foreach (RegionEvent ev in regionEvents)
				{
					if (ev.bBegin && ev.otherEvent != null)
					{
						// Add the event to an available track
						bool bFoundTrack = false;
						foreach (RegionEventTrack track in tracks)
						{
							if (track.TryAddEvent(ev))
							{
								bFoundTrack = true;
								break;
							}
						}
						if (!bFoundTrack)
						{
							RegionEventTrack newTrack = new RegionEventTrack(ev.category, startTime, endTime, ev.filterInfo, trackWidth, 20);
							if (newTrack.TryAddEvent(ev))
							{
								tracks.Add(newTrack);
							}
						}
					}
				}

				tracks.Sort();
				double tracksHeight = ComputeTrackLayout(tracks);

				List<TrackMarker> frameMarkers = null;
				if (bShowFrameMarkers)
				{
					double frametimeSumSeconds = frameTimeStat.total / 1000.0;
					if (frametimeSumSeconds < endTime * 0.95)
					{
						Console.WriteLine($"Warning: TimingRegionSummary frame markers disabled: frametime sum ({frametimeSumSeconds:0.00}s) is significantly shorter than the region end time ({endTime:0.00}s)");
					}
					else
					{
						frameMarkers = ComputeFrameMarkers(frameTimeStat, startTime, endTime);
					}
				}
				bool bHasMarkers = frameMarkers != null && frameMarkers.Count > 0;

				double rightEdgeX = imageWidth - 25;
				double markerWidth = rightEdgeX - headerWidth;
				double imageHeight = tracksHeight + (bHasMarkers ? 16 : 0);

				htmlSection.WriteLine($"<svg version='1.1' xmlns='http://www.w3.org/2000/svg' xmlns:xlink='http://www.w3.org/1999/xlink' width='{imageWidth}' height='{imageHeight}'>");

				// Backgrounds, category labels and separators (under everything)
				foreach (RegionEventTrack track in tracks)
				{
					track.DrawBackgroundAndHeader(htmlSection, headerWidth, rightEdgeX);
				}

				// Frame marker lines and bottom labels (above backgrounds, under regions)
				if (bHasMarkers)
				{
					DrawMarkers(htmlSection, frameMarkers, headerWidth, markerWidth, startTime, endTime, 0, tracksHeight, tracksHeight + 12);
				}

				// Region rects and clipped text per track
				for (int i = 0; i < tracks.Count; i++)
				{
					tracks[i].DrawRegions(htmlSection, sectionId + "_t" + i, headerWidth, bHasMarkers);
				}

				// Vertical dashed lines marking the left and right edges of the track area
				string edgeStyle = "stroke:#808080;stroke-width:2";
				htmlSection.WriteLine($"<line x1='{headerWidth-1}' y1='0' x2='{headerWidth-1}' y2='{tracksHeight}' style='{edgeStyle}' stroke-dasharray='5,5'/>");
				htmlSection.WriteLine($"<line x1='{rightEdgeX}' y1='0' x2='{rightEdgeX}' y2='{tracksHeight}' style='{edgeStyle}' stroke-dasharray='5,5'/>");

				htmlSection.WriteLine("</svg>");
			}

			// Output row data showing the total time for each region
			Dictionary<string, double> regionTotalTimes = new Dictionary<string, double>();
			foreach (RegionEvent ev in regionEvents)
			{
				if ( ev.bBegin )
				{
					if (!regionTotalTimes.ContainsKey(ev.GetFullName()))
					{
						regionTotalTimes[ev.GetFullName()] = 0;
					}
					regionTotalTimes[ev.GetFullName()] += ev.otherEvent.timestamp - ev.timestamp;
				}
			}

			if (metricPrefix != null && rowData != null)
			{
				foreach (KeyValuePair<string, double> pair in regionTotalTimes)
				{
					string name = metricPrefix + "/" + pair.Key;
					rowData.Add(new SummaryTableElement(SummaryTableElement.Type.SummaryTableMetric, name, pair.Value, null, ""));
				}
			}
			if (htmlSection != null && bShowTimingTable)
			{
				htmlSection.WriteLine("<h3 class='collapsibleHeading collapsed'>Region durations</h3>");
				htmlSection.WriteLine("<div class='collapsibleSection collapsed'>");
				htmlSection.WriteLine("<div class='collapsibleSectionInner'>");
				htmlSection.WriteLine("<table border='0' style='width:1000'>");
				htmlSection.WriteLine("<tr><th>Region</th><th>Time (s)</th></tr>");
				List<KeyValuePair<string, double>> regionTimingsSorted = new List<KeyValuePair<string, double>>(regionTotalTimes);
				regionTimingsSorted.Sort((a, b) => a.Key.CompareTo(b.Key));

				foreach (KeyValuePair<string, double> pair in regionTimingsSorted)
				{
					if (pair.Value>=0.01)
					{
						htmlSection.WriteLine($"<tr><td>{pair.Key}</td><td>{String.Format("{0:0.00}", pair.Value)}</td></tr>");
					}
				}
				htmlSection.WriteLine("</table>");
				htmlSection.WriteLine("</div>");
				htmlSection.WriteLine("</div>");
			}
			return htmlSection;
		}
		public override void PostInit(ReportTypeInfo reportTypeInfo, CsvStats csvStats)
		{
		}

		string title;
		string beginEventName;
		string endEventName;
		string metricPrefix;
		bool bShowTimingTable;
		bool bShowFrameMarkers;
		bool bFindLast;
		List<RegionFilterInfo> regionFilters = new List<RegionFilterInfo>();

		// Javascript for timing region popups
		private static string regionPopupJavascript = @"<script>
			if (!window.__timingRegionPopupInit) {
				window.__timingRegionPopupInit = true;
				var popup = document.createElement('div');
				popup.id = 'timingRegionPopup';
				popup.style.cssText = 'display:none;position:absolute;background:white;border:2px solid #333;border-radius:6px;box-shadow:0 4px 20px rgba(0,0,0,0.3);padding:22px;min-width:320px;max-width:80vw;max-height:80vh;overflow:auto;z-index:10000;font-family:verdana;font-size:13px;';
				popup.innerHTML = '<button id=""timingRegionPopupClose"" aria-label=""Close"" style=""position:absolute;top:4px;right:6px;background:none;border:none;font-size:20px;cursor:pointer;line-height:1;color:#555;padding:2px 6px;"">&times;</button><div style=""word-break:break-all;padding-right:22px;""><span id=""timingRegionPopupName""></span></div><div id=""timingRegionPopupCategoryRow"" style=""margin-top:10px;""><strong>Category:</strong> <span id=""timingRegionPopupCategory""></span></div><div style=""margin-top:10px;""><strong>Duration:</strong> <span id=""timingRegionPopupDuration""></span></div><div id=""timingRegionPopupFrameRow"" style=""margin-top:10px;""><strong id=""timingRegionPopupFrameLabel""></strong> <span id=""timingRegionPopupFrame""></span></div>';
				document.body.appendChild(popup);
				var selectedRect = null, selectedFill = null;
				function clearSelection() {
					if (selectedRect) { selectedRect.style.fill = selectedFill; selectedRect = null; selectedFill = null; }
				}
				function hidePopup() { 
					popup.style.display = 'none'; clearSelection(); 
				}
				document.getElementById('timingRegionPopupClose').addEventListener('click', hidePopup);
				document.addEventListener('click', function(e) {
					var el = e.target && e.target.closest ? e.target.closest('.timing-region-rect') : null;
					if (!el) return;
					if (el === selectedRect) {
						hidePopup();
						return;
					}
					clearSelection();
					selectedRect = el;
					selectedFill = el.style.fill;
					el.style.fill = '#ffff00';
					document.getElementById('timingRegionPopupName').textContent = el.getAttribute('data-trn');
					document.getElementById('timingRegionPopupDuration').textContent = el.getAttribute('data-trd');
					var category = el.getAttribute('data-trc') || '';
					document.getElementById('timingRegionPopupCategory').textContent = category;
					document.getElementById('timingRegionPopupCategoryRow').style.display = category ? '' : 'none';
					var frame = el.getAttribute('data-trf') || '';
					document.getElementById('timingRegionPopupFrameLabel').textContent = frame.indexOf('-') >= 0 ? 'Frames:' : 'Frame:';
					document.getElementById('timingRegionPopupFrame').textContent = frame;
					document.getElementById('timingRegionPopupFrameRow').style.display = frame ? '' : 'none';
					var cursorOffset = 12;
					popup.style.visibility = 'hidden';
					popup.style.left = '0px';
					popup.style.top = '0px';
					popup.style.display = 'block';
					var popupWidth = popup.offsetWidth;
					var scrollX = window.scrollX || window.pageXOffset || 0;
					var viewportWidth = window.innerWidth;
					var popupX = e.pageX + cursorOffset;
					if (popupX + popupWidth > scrollX + viewportWidth - cursorOffset) {
						popupX = Math.max(scrollX + cursorOffset, e.pageX - popupWidth - cursorOffset);
					}
					popup.style.left = popupX + 'px';
					popup.style.top = (e.pageY + cursorOffset) + 'px';
					popup.style.visibility = 'visible';
				});
				document.addEventListener('keydown', function(e) {
					if (e.key === 'Escape') hidePopup();
				});
			}
			</script>";

	};

}