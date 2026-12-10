// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UbaNetworkServer.h" // UBA_STALL_DIAGNOSTICS

namespace uba
{
	// Self-contained dashboard served at '/'. Polls /api/stats once a second.
	static constexpr char g_cacheServiceWebPage[] = R"UBAHTML(<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8">
<title>UBA Cache Server</title>
<style>
:root {
  --page: #0d0d0d;
  --surface: #1a1a19;
  --ink: #ffffff;
  --ink2: #c3c2b7;
  --muted: #898781;
  --grid: #2c2c2a;
  --baseline: #383835;
  --border: rgba(255,255,255,0.10);
  --sent: #3987e5;
  --recv: #199e70;
  --warning: #fab219;
  --critical: #d03b3b;
}
* { box-sizing: border-box; }
body { margin: 0; padding: 20px 24px; background: var(--page); color: var(--ink); font: 14px/1.45 system-ui, -apple-system, "Segoe UI", sans-serif; }
h1 { font-size: 18px; font-weight: 600; margin: 0 0 4px; }
h2 { font-size: 13px; font-weight: 600; color: var(--ink2); margin: 24px 0 8px; text-transform: uppercase; letter-spacing: 0.04em; }
h2[data-sec] { cursor: pointer; user-select: none; }
h2 .tgl { display: inline-block; width: 1.1em; color: var(--muted); }
#sub { color: var(--muted); font-size: 12px; margin-bottom: 16px; }
.banner { display: none; margin: 0 0 16px; padding: 10px 14px; border-radius: 6px; font-weight: 600; }
.banner.show { display: block; }
#errbanner { background: rgba(208,59,59,0.15); color: var(--critical); border: 1px solid var(--critical); }
#mntbanner { background: rgba(250,178,25,0.12); color: var(--warning); border: 1px solid var(--warning); }
.tiles { display: grid; grid-template-columns: repeat(auto-fill, minmax(170px, 1fr)); gap: 12px; }
.tile { background: var(--surface); border: 1px solid var(--border); border-radius: 8px; padding: 12px 14px; min-height: 120px; }
.tile .label { color: var(--muted); font-size: 12px; }
.tile .value { font-size: 24px; font-weight: 600; margin-top: 2px; }
.tile .sub { color: var(--ink2); font-size: 12px; margin-top: 2px; }
.card { background: var(--surface); border: 1px solid var(--border); border-radius: 8px; padding: 14px; margin-top: 12px; position: relative; }
.legend { display: flex; gap: 16px; font-size: 12px; color: var(--ink2); margin-bottom: 8px; }
.legend span::before { content: ""; display: inline-block; width: 10px; height: 10px; border-radius: 2px; margin-right: 6px; vertical-align: -1px; }
.legend .sent::before { background: var(--sent); }
.legend .recv::before { background: var(--recv); }
canvas { display: block; width: 100%; height: 160px; }
#tooltip { display: none; position: absolute; pointer-events: none; background: #242423; border: 1px solid var(--border); border-radius: 6px; padding: 6px 10px; font-size: 12px; color: var(--ink2); white-space: nowrap; }
.ctxmenu { display: none; position: fixed; z-index: 50; background: var(--surface); border: 1px solid var(--border); border-radius: 6px; padding: 4px; box-shadow: 0 4px 16px rgba(0,0,0,0.4); min-width: 120px; }
.ctxmenu button { display: block; width: 100%; text-align: left; background: transparent; border: none; color: var(--ink2); padding: 6px 10px; font: 12px system-ui, sans-serif; cursor: pointer; border-radius: 4px; }
.ctxmenu button:hover { background: var(--grid); color: var(--ink); }
.ctxmenu button.danger:hover { color: var(--critical); }
.metaclick { color: var(--sent); text-decoration: underline dotted; text-decoration-color: var(--border); cursor: pointer; }
.metaclick:hover { text-decoration-color: var(--sent); }
table { width: 100%; border-collapse: collapse; background: var(--surface); border: 1px solid var(--border); border-radius: 8px; overflow: hidden; }
th, td { text-align: left; padding: 7px 12px; font-size: 13px; border-bottom: 1px solid var(--grid); }
th { color: var(--muted); font-weight: 500; font-size: 12px; }
td.num, th.num { text-align: right; font-variant-numeric: tabular-nums; }
tr:last-child td { border-bottom: none; }
.stale { opacity: 0.45; }
#empty, #bucketsempty, #maintempty { color: var(--muted); padding: 10px 12px; }
#settingstable td:last-child, #envtable td:last-child { color: var(--muted); }
h2 button.act, h2 select.act { margin-left: 14px; text-transform: none; letter-spacing: normal; }
tr.old td { opacity: 0.45; }
tr.old td:last-child { opacity: 1; }
button.act, select.act { background: transparent; border: 1px solid var(--border); color: var(--ink2); border-radius: 5px; padding: 2px 10px; font: 12px system-ui, sans-serif; cursor: pointer; }
button.act:hover, select.act:hover { border-color: var(--sent); color: var(--sent); }
select.act option { background: var(--surface); color: var(--ink); }
h1 span { color: var(--muted); font-size: 0.7em; font-weight: normal; }
td a { color: var(--sent); text-decoration: none; }
td a:hover { text-decoration: underline; }
th.sort { cursor: pointer; user-select: none; }
th.chk, td.chk { width: 24px; }
input[type=checkbox] { accent-color: var(--sent); }
@keyframes valueflash { 0%, 60% { color: var(--sent); } 100% { } }
.flash { animation: valueflash 1.4s ease-out; }
#errtable a { color: var(--sent); text-decoration: none; }
#errtable a:hover { text-decoration: underline; }
@keyframes rowflash { 0%, 60% { background: rgba(57,135,229,0.18); } 100% { } }
tr.hilite td { animation: rowflash 2.5s ease-out; }
</style>
</head>
<body>
<h1>UBA Cache Server <span id="host"></span></h1>
<div id="sub">live status &mdash; update every <select id="pollrate" class="act"><option value="100">0.1s</option><option value="500">0.5s</option><option value="1000" selected>1s</option><option value="5000">5s</option><option value="10000">10s</option></select> &nbsp; Times: <select id="timemode" class="act"><option value="rel" selected>relative</option><option value="local">local</option><option value="utc">UTC</option></select></div>
<div id="errbanner" class="banner">&#9888; No data</div>
<div id="mntbanner" class="banner">&#9881; Cache server is running maintenance &mdash; detailed stats unavailable</div>

<div class="tiles" id="tiles">
  <div class="tile" title="Cache entry lookups that found a match, since boot"><div class="label">Hit rate</div><div class="value" id="hitrate">&mdash;</div><div class="sub" id="hitmiss"></div></div>
  <div class="tile" title="Cached command results across all buckets"><div class="label">Cache entries</div><div class="value" id="entries">&mdash;</div><div class="sub" id="buckets"></div></div>
  <div class="tile" title="Content-addressed storage holding the actual file payloads"><div class="label">CAS storage</div><div class="value" id="cassize">&mdash;</div><div class="sub" id="cascount"></div><div class="sub" id="casvalid"></div></div>
  <div class="tile" title="Cas force-deleted (capacity/disk eviction or bad content) while cache entries still referenced it. The keys are broadcast to buckets, which drop entries whose outputs are gone and strip refs for inputs; the file is deleted when the last ref is released. Pending = keys not yet consumed by every bucket"><div class="label">Evicted referenced</div><div class="value" id="evictedref">&mdash;</div><div class="sub" id="evictedrefsub"></div></div>
  <div class="tile" title="Connected clients and their tcp connections. Peaks are since boot"><div class="label">Clients</div><div class="value" id="clients">&mdash;</div><div class="sub" id="tcps"></div><div class="sub" id="peak"></div></div>
  <div class="tile"><div class="label">Uptime</div><div class="value" id="uptime">&mdash;</div><div class="sub" id="lastmnt"></div></div>
  <div class="tile" title="Bytes sent over the network since boot"><div class="label">Total sent</div><div class="value" id="sent">&mdash;</div><div class="sub" id="sentrate"></div></div>
  <div class="tile" title="Bytes received over the network since boot"><div class="label">Total received</div><div class="value" id="recv">&mdash;</div><div class="sub" id="recvrate"></div></div>
  <div class="tile" title="Messages handled since boot, across all clients. Stalls = messages that had to wait for a free worker - the server is cpu/network/io bound when this grows"><div class="label">RPC</div><div class="value" id="rpc">&mdash;</div><div class="sub" id="rpcrate"></div><div class="sub" id="rpcwaiting"></div><div class="sub" id="rpcstalls"></div></div>
  <div class="tile" title="Failures since boot: failed message handling (msg), connection timeouts, corrupt store rejects, failed cas fetches, network version mismatches and crypto handshake mismatches"><div class="label">Errors</div><div class="value" id="errors">&mdash;</div><div class="sub" id="errordetail"></div></div>
  <div class="tile" title="Process memory usage (working set)"><div class="label">Memory</div><div class="value" id="memory">&mdash;</div><div class="sub"></div></div>
  <div class="tile" id="mmaptile" style="display:none" title="Process memory mappings (vmas) vs the kernel limit (vm.max_map_count). Every mapped cas file consumes one. mmap fails with ENOMEM at the limit regardless of free ram - stores/fetches pause and retry while exhausted. Raise the sysctl if this trends toward the limit"><div class="label">Memory maps</div><div class="value" id="mmaps">&mdash;</div><div class="sub" id="mmapsub"></div></div>
  <div class="tile" title="System-wide cpu usage. Combine with RPC stalls: stalls + high cpu = cpu bound"><div class="label">CPU</div><div class="value" id="cpu">&mdash;</div><div class="sub" id="cpucores"></div></div>
  <div class="tile" title="Cpu time spent idle waiting for I/O (iowait, linux only). Combine with RPC stalls: stalls + high iowait = disk bound"><div class="label">I/O wait</div><div class="value" id="iowait">&mdash;</div><div class="sub">of total cpu time</div></div>
  <div class="tile" title="Free disk space on the volume holding the cache root directory"><div class="label">Disk free</div><div class="value" id="diskfree">&mdash;</div><div class="sub" id="diskdir"></div></div>
  <div class="tile" id="nictile" style="display:none" title="AWS ENA hypervisor throttling (ethtool allowance-exceeded counters). pps = packet rate cap; this is what limits throughput when not using jumbo frames. bw in/out = bandwidth cap. Value is drops/s right now; sub shows totals since boot"><div class="label">NIC throttling</div><div class="value" id="nicthrottle">&mdash;</div><div class="sub" id="nicdetail"></div></div>
</div>

)UBAHTML"
R"UBAHTML(<h2 data-sec="thru">Throughput</h2>
<div class="card">
  <div class="legend"><span class="sent">Sent /s</span><span class="recv">Received /s</span></div>
  <canvas id="chart"></canvas>
  <div id="tooltip"></div>
  <div id="bucketMenu" class="ctxmenu"><button data-act="copy">Copy</button><button data-act="clear" class="danger">Clear</button></div>
</div>

<h2 data-sec="hit">Hit rate</h2>
<div class="card">
  <div class="legend"><span class="sent">Hits / fetches (30s window)</span></div>
  <canvas id="hitchart"></canvas>
</div>

<h2 data-sec="clients">Clients <select id="histcount" class="act" title="How many rows to show. Active clients are always shown; remaining rows fill up with the most recently disconnected"><option value="0">Active only</option><option value="10" selected>Last 10</option><option value="50">Last 50</option><option value="100">Last 100</option><option value="200">Last 200</option></select> <select id="clientsrate" class="act" title="Refresh rate"><option value="1000">1s</option><option value="2000" selected>2s</option><option value="5000">5s</option><option value="10000">10s</option></select> <button id="clientsbulk" class="act" style="display:none">Disconnect/Remove selected</button></h2>
<table id="clientstable">
  <thead><tr>
    <th class="chk"><input type="checkbox" id="clientsall"></th>
    <th class="num sort" data-key="id" title="Client id, unique per connect">Id</th><th class="sort" data-key="hint" title="Name/description the client sent when connecting">Hint</th><th class="num sort" data-key="version" title="Cache network protocol version of the client">Ver</th><th class="sort" data-key="readonly" title="readonly clients can fetch but not store">Mode</th><th class="num sort" data-key="connectedMs" title="How long the client has been connected (or was connected, for disconnected clients)">Session</th><th class="num sort" data-key="disconnectedMs" title="How long ago the client disconnected">Disconnected</th><th class="num sort" data-key="tcpConnections" title="Tcp connections the client holds right now (peak count for disconnected clients)">Connections</th>
    <th class="num sort" data-key="fetchCount" title="Cache entry lookups made by the client">Fetches</th><th class="num sort" data-key="hitCount" title="Fetches that found a matching cache entry">Hits</th><th class="num sort" data-key="hitRate" title="Hits / fetches">Hit %</th><th class="num sort" data-key="storeCount" title="Cache entries stored by the client">Stores</th><th class="num sort" data-key="sentBytes" title="Bytes sent to the client">Sent</th><th class="num sort" data-key="sendQueuePeakBytes" title="Highest amount of bytes ever queued in the server's threaded-send handoff buffers for a single connection of this client. High values mean the client at some point could not keep up with what the server sent. Always 0 unless threaded send with handoff is enabled">Peak queue</th><th class="num sort" data-key="recvBytes" title="Bytes received from the client">Received</th><th class="num sort" data-key="bytesPerStore" title="Received bytes divided by stores - clients with a high value upload huge cache entries and are the main storage/eviction pressure">Bytes/store</th>
    <th class="num sort" data-key="rttUs" title="Smoothed round trip time to the client (worst connection)">RTT</th><th class="num sort" data-key="mss" title="Tcp max segment size. ~1448 on a normal path, ~8949 when jumbo frames are active end-to-end">MSS</th><th class="num sort" data-key="wndLimPct" title="Share of send time stalled on the client's receive window (tcpi_rwnd_limited / busy). High values mean throughput is window-limited, not bandwidth-limited">Wnd stall</th><th class="num sort" data-key="bufLimPct" title="Share of send time stalled on the local send buffer (tcpi_sndbuf_limited / busy). High values mean send buffer too small. On windows servers this also includes time the application had nothing to send, so ~100% on an idle client is normal there">Buf stall</th><th class="sort" data-key="timestamps" title="Tcp timestamps (PAWS). Required for safe high throughput; without them the 32-bit sequence space limits transfer rate">TS</th><th class="num sort" data-key="retrans" title="Retransmitted segments, summed over the client's connections">Retrans</th>
    <th class="sort" data-key="message" title="Why the server dropped the client. Empty when the client disconnected normally">Message</th><th></th>
  </tr></thead>
  <tbody></tbody>
</table>
<div id="empty">No clients</div>

<h2 data-sec="errors">Warnings &amp; errors <select id="errcount" class="act" title="How many of the most recent warnings/errors to show"><option value="25">Last 25</option><option value="50" selected>Last 50</option><option value="100">Last 100</option></select> <select id="errrate" class="act" title="Refresh rate"><option value="2000">2s</option><option value="5000" selected>5s</option><option value="10000">10s</option><option value="30000">30s</option></select> <button id="errcopy" class="act" style="display:none">Copy selected</button> <button id="errclear" class="act">Clear</button></h2>
<table id="errtable">
  <thead><tr><th class="chk"><input type="checkbox" id="errall"></th><th class="num" title="When the line was logged">When</th><th title="Log level">Type</th><th title="Log line as written to the server log">Message</th></tr></thead>
  <tbody></tbody>
</table>
<div id="errempty">No warnings or errors</div>

<h2 data-sec="maint">Maintenance history <select id="maintcount" class="act"><option value="10">Last 10</option><option value="25">Last 25</option><option value="50">Last 50</option><option value="100">Last 100</option></select> <select id="maintrate" class="act" title="Refresh rate"><option value="1000">1s</option><option value="2000">2s</option><option value="5000">5s</option><option value="10000" selected>10s</option><option value="30000">30s</option></select> <button id="runmaint" class="act">Run maintenance</button> <button id="validatecas" class="act">Validate cas</button> <button id="deletebadcas" class="act" style="display:none">Delete bad cas</button> <button id="downloadcas" class="act">Download cas entry</button> <button id="deletecas" class="act">Delete cas entry</button></h2>
<table id="mainttable">
  <thead><tr>
    <th class="num sort" data-key="agoMs" title="When the maintenance ran">When</th><th class="num sort" data-key="bucket" title="Bucket the maintenance ran on (each bucket maintains independently)">Bucket</th><th class="num sort" data-key="durationMs" title="How long the maintenance took">Duration</th><th class="num sort" data-key="entriesAdded" title="Cache entries stored to the bucket since its previous maintenance">Entries added</th><th class="num sort" data-key="overwritten" title="Entries erased at store time since the previous maintenance because the same inputs produced new outputs (rebuild churn). Entries added minus overwritten is roughly the net entry growth">Overwritten</th><th class="num sort" data-key="addedBytes" title="Output cas bytes (compressed) published to the bucket since its previous maintenance - storage pressure caused by this bucket's stores">Added bytes</th><th class="num sort" data-key="deletedCas" title="Cas files deleted (expired, orphaned or over capacity)">Deleted cas</th><th class="num sort" data-key="deletedEntries" title="Cache entries removed">Deleted entries</th><th class="num sort" data-key="expired" title="Cache entries found older than the expiration setting">Expired</th><th class="num sort" data-key="corrupt" title="Cache entries dropped because their offsets didn't resolve against the tables - historical corruption or a live client-reported bad reference. Nonzero here means this run found and fixed something">Corrupt</th>
    <th class="num sort" data-key="casCount" title="Total cas files (and bytes) after the run">Cas files</th><th class="num sort" data-key="entries" title="Cache entries left in the bucket after the run">Entries</th><th class="num sort" data-key="oldestMs" title="Age of the oldest cache entry (creation time) in the bucket">Oldest</th><th class="num sort" data-key="unusedMs" title="Longest time a cache entry in the bucket has been unused">Unused</th>
  </tr></thead>
  <tbody></tbody>
</table>
<div id="maintempty">No maintenance yet</div>

<h2 data-sec="buckets">Buckets <select id="bucketscount" class="act" title="Rows to show, applied after sorting - sort by Retention and show Top 50 to get a split-priority list"><option value="50" selected>Top 50</option><option value="100">Top 100</option><option value="500">Top 500</option><option value="0">All</option></select> <label class="act" title="Only buckets with a warning: caskey table over max size, entries sacrificed by the overflow squeeze in the last day, full maintenance starved, or expiration enforced below configured"><input type="checkbox" id="bucketsproblems">problems</label> <select id="bucketsrate" class="act" title="Refresh rate"><option value="2000">2s</option><option value="5000" selected>5s</option><option value="10000">10s</option><option value="30000">30s</option></select> <button id="bucketsmaintain" class="act" style="display:none">Maintain selected</button> <button id="bucketsdownload" class="act" style="display:none">Download selected</button> <button id="bucketsbulk" class="act" style="display:none">Delete selected</button></h2>
<div id="bucketsagg" class="legend"></div>
<table id="bucketstable">
  <thead><tr>
    <th class="chk"><input type="checkbox" id="bucketsall"></th>
    <th class="num sort" data-key="index" title="Bucket number used in the server log (&quot;Bucket 6&quot;)">#</th><th class="num sort" data-key="id" title="Bucket id. The part in parentheses is the client bucket id as it appears in UBT logs (&quot;Cache bucket N used&quot;); high bits are client config flags (case sensitivity, roots, bucket version)">Id</th><th class="num sort" data-key="version" title="Path table format version">Version</th><th class="num sort" data-key="keys" title="Unique cache keys - one per cached command line">Keys</th><th class="num sort" data-key="entries" title="Cache entries - a key can hold several entries with different inputs">Entries</th><th class="num sort" data-key="entrySize" title="Total bytes of cache entry data">Entry size</th>
    <th class="num sort" data-key="pathCount" title="File paths referenced by the bucket">Paths</th><th class="num sort" data-key="pathSize" title="Byte size of the path table">Path table</th><th class="num sort" data-key="keyCount" title="Cas keys referenced by the bucket">Cas keys</th><th class="num sort" data-key="keySize" title="Byte size of the cas key table">Key table</th><th class="num sort" data-key="lastUsedMs" title="Last time a client touched the bucket - entry hits/stores and table/entry fetches">Last used</th><th class="num sort" data-key="lastFullMaintenanceMs" title="Last full maintenance - a run that had the bucket exclusively (zero clients); only those compact, save and enforce the cas table max. 'waiting X' = the bucket is dirty or overflowing but attached clients have starved the exclusive steps for this long; orange when the caskey table is over its max size and compaction is being held up">Last maintenance</th><th class="num sort" data-key="retentionMs" title="Longest time any entry has gone unused - the bucket's measured retention. Orange 'trimmed N' = the last full maintenance deleted N entries at this age to shrink an overflowing caskey table, entries that would have survived configured expiration - split the bucket or raise the max table size. '(no removals)' = nothing has been age-deleted since boot, so the number is just the oldest untouched entry (for a young bucket, its age), not an enforced floor">Retention</th><th class="num sort" data-key="expirationS" title="Expiration used by the last full maintenance. Lower than configured when the caskey table overflowed and entries had to expire earlier to shrink it">Expiration</th><th class="num sort" data-key="used" title="Connected clients currently using the bucket">Active clients</th><th class="num sort" data-key="metadataCount" title="Number of metadata strings attached to this bucket via AddBucketMetadata. Hover a row's count to preview the strings, click for copy/clear options">Metadata</th><th class="num sort" data-key="lastClient" title="Last client that touched the bucket - what builds populate it. Shows the client name when one was reported (a leading hyperlink collapses to the text in parentheses, click to open); falls back to the client id">Last client</th><th class="num sort" data-key="storedBytes" title="Output cas bytes (compressed) published to this bucket since boot - which buckets drive storage growth">Uploaded</th><th class="num sort" data-key="largestEntryBytes" title="Largest single cache entry (sum of its output cas bytes) stored since boot">Largest store</th>
  </tr></thead>
  <tbody></tbody>
</table>
<div id="bucketsshown" class="legend" style="display:none"></div>
<div id="bucketsempty">No buckets</div>

<h2 data-sec="metadata">Server metadata <select id="metadatarate" class="act" title="Refresh rate"><option value="2000">2s</option><option value="5000" selected>5s</option><option value="10000">10s</option><option value="30000">30s</option></select> <button id="metadatacopy" class="act" style="display:none">Copy selected</button> <button id="metadatabulk" class="act" style="display:none">Delete selected</button></h2>
<table id="metadatatable">
  <thead><tr><th class="chk"><input type="checkbox" id="metadataall"></th><th>Key</th><th>Value</th><th></th></tr></thead>
  <tbody></tbody>
</table>

)UBAHTML"
#if UBA_STALL_DIAGNOSTICS
R"UBAHTML(<h2 data-sec="stalls">Stall breakdown</h2>
<div id="stallinfo" class="legend"></div>
<table id="stalltable">
  <thead><tr><th title="What a busy worker was doing when a message had to wait for a free worker. Message type names come from the handler that held the worker; WaitBucketMaintenance = handler parked behind bucket maintenance; AdditionalWork = internal work (maintenance passes etc)">Work</th><th class="num" title="Times seen on a busy worker across all stall samples (at most 10 samples/s, only while this table is visible)">Seen</th></tr></thead>
  <tbody></tbody>
</table>

)UBAHTML"
#endif
R"UBAHTML(<h2 data-sec="settings">Settings</h2>
<table id="settingstable">
  <thead><tr><th>Setting</th><th>Value</th><th>Description</th></tr></thead>
  <tbody></tbody>
</table>

<h2 data-sec="env">Environment</h2>
<table id="envtable">
  <thead><tr><th>Property</th><th>Value</th><th>Description</th></tr></thead>
  <tbody></tbody>
</table>

<script>
)UBAHTML" // MSVC C2026: single string literal max ~16kb; adjacent literals concatenate
R"UBAHTML('use strict';
const $ = id => document.getElementById(id);
const secHidden = new Set(JSON.parse(localStorage.getItem('ubaSecHidden') || '["stalls","maint","buckets","errors","metadata"]'));
const secVisible = k => !secHidden.has(k);

function fmtBytes(b) {
  const units = ['B', 'KB', 'MB', 'GB', 'TB', 'PB'];
  let i = 0;
  while (b >= 1024 && i < units.length - 1) { b /= 1024; i++; }
  return (i && b < 10 ? b.toFixed(1) : Math.round(b)) + ' ' + units[i];
}
function fmtCount(n) {
  if (n >= 1e9) return (n / 1e9).toFixed(1) + 'b';
  if (n >= 1e6) return (n / 1e6).toFixed(1) + 'm';
  if (n >= 1e3) return (n / 1e3).toFixed(1) + 'k';
  return String(n);
}
function fmtDur(ms) {
  const s = Math.floor(ms / 1000);
  if (s < 60) return s + 's';
  if (s < 3600) { const sec = s % 60; return Math.floor(s / 60) + 'm' + (sec ? ' ' + sec + 's' : ''); }
  if (s < 86400) { const m = Math.floor((s % 3600) / 60); return Math.floor(s / 3600) + 'h' + (m ? ' ' + m + 'm' : ''); }
  const h = Math.floor((s % 86400) / 3600); return Math.floor(s / 86400) + 'd' + (h ? ' ' + h + 'h' : '');
}

let timeMode = 'rel';
function fmtWhen(agoMs) { // agoMs = ms since the event, as of the last poll
  if (timeMode === 'rel') return fmtDur(agoMs) + ' ago';
  const d = new Date(Date.now() - agoMs);
  if (timeMode === 'utc') return d.toISOString().replace('T', ' ').replace(/\.\d+Z$/, ' UTC');
  const p = n => String(n).padStart(2, '0'); // local, iso date order: 2026-07-15 15:47:02
  return d.getFullYear() + '-' + p(d.getMonth() + 1) + '-' + p(d.getDate()) + ' ' + p(d.getHours()) + ':' + p(d.getMinutes()) + ':' + p(d.getSeconds());
}

const WINDOW_MS = 120000; // graphs show a fixed 2 min window (x-axis is time, so faster polling = denser, not faster scroll)
const HITWIN_MS = 15000;  // hit-rate smoothing window
const MAX_SAMPLES = 6000; // safety cap on stored samples (2 min at 0.1s = 1200; headroom)
let prev = null;
const history = []; // {t, sentRate, recvRate, dFetch, dHit}

function render(s) {
  $('errbanner').classList.remove('show');
  $('mntbanner').classList.toggle('show', !!s.maintenance);
  document.body.classList.remove('stale');

  const miss = s.fetchCount - s.hitCount;
  $('hitrate').textContent = s.fetchCount ? (100 * s.hitCount / s.fetchCount).toFixed(1) + '%' : '—';
  $('hitmiss').textContent = fmtCount(s.hitCount) + ' hits, ' + fmtCount(miss) + ' misses';
  $('entries').textContent = fmtCount(s.entryCount);
  if (s.hostname) {
    const parts = [s.hostname];
    if (s.version) parts.push('v' + s.version);
    if (s.networkVersion) parts.push('cache v' + s.networkVersion);
    $('host').textContent = '(' + parts.join(' · ') + ')';
    document.title = 'UBA Cache Server (' + s.hostname + ')';
  }
  $('uptime').title = 'started ' + new Date(Date.now() - s.uptimeMs).toLocaleString();
  $('clients').textContent = s.clientCount;
  $('tcps').textContent = 'using ' + s.tcpConnectionCount + ' tcp';
  $('peak').textContent = 'peak ' + s.peakConnectionCount + ' clients, ' + s.tcpPeakConnectionCount + ' tcp';
  $('uptime').textContent = fmtDur(s.uptimeMs);
  $('lastmnt').textContent = s.bucketsInMaintenance ? s.bucketsInMaintenance + ' bucket(s) in maintenance' : (s.msSinceLastMaintenance ? 'maintenance ' + fmtDur(s.msSinceLastMaintenance) + ' ago' : 'no maintenance yet');
  $('sent').textContent = fmtBytes(s.totalSentBytes);
  $('recv').textContent = fmtBytes(s.totalRecvBytes);
  if (s.casValidation) {
    const v = s.casValidation;
    $('casvalid').textContent = 'validated ' + fmtDur(v.agoMs) + ' ago: ' + (v.bad ? v.bad + ' bad' : 'all ok') + ' of ' + fmtCount(v.total) + ' (' + fmtDur(v.durationMs) + ')';
    $('casvalid').style.color = v.bad ? 'var(--critical)' : '';
    $('deletebadcas').style.display = v.bad ? '' : 'none';
  }

  if (s.errors) {
    const e = s.errors;
    const total = e.messages + e.timeouts + e.corruptStores + e.versionMismatches + e.fetchFails + (e.cryptoMismatches || 0);
    $('errors').textContent = fmtCount(total);
    $('errors').style.color = total ? 'var(--critical)' : '';
    $('errordetail').textContent = total
      ? e.messages + ' msg, ' + e.timeouts + ' timeout, ' + e.corruptStores + ' corrupt, ' + e.fetchFails + ' fetch, ' + e.versionMismatches + ' version, ' + (e.cryptoMismatches || 0) + ' crypto'
      : 'no failures since boot';
  }
  $('memory').textContent = s.memoryBytes ? fmtBytes(s.memoryBytes) : '—';
  if (s.memoryMapCount) {
    $('mmaptile').style.display = '';
    $('mmaps').textContent = fmtCount(s.memoryMapCount);
    const mapFill = s.memoryMapMax ? 100 * s.memoryMapCount / s.memoryMapMax : 0;
    $('mmapsub').textContent = s.memoryMapMax ? Math.round(mapFill) + '% of ' + fmtCount(s.memoryMapMax) + ' (vm.max_map_count)' : 'limit unknown';
    $('mmaps').style.color = mapFill > 90 ? 'var(--critical)' : (mapFill > 75 ? 'var(--warning)' : '');
  }
  $('evictedref').textContent = fmtCount(s.forceDeletedTotal || 0);
  $('evictedrefsub').textContent = s.forceDeletedPending ? fmtCount(s.forceDeletedPending) + ' awaiting bucket consumption' : 'none pending';
  $('diskfree').textContent = s.diskFreeBytes ? fmtBytes(s.diskFreeBytes) : '—';
  $('diskfree').style.color = (s.diskFreeBytes && s.diskFreeBytes < 10 * 1024 * 1024 * 1024) ? 'var(--critical)' : '';

  if (s.details) {
    $('cassize').textContent = fmtBytes(s.details.casTotalBytes);
    const fill = s.details.casCapacityBytes ? Math.round(100 * s.details.casTotalBytes / s.details.casCapacityBytes) : 0;
    $('cascount').textContent = fmtCount(s.details.casCount) + ' files, ' + fill + '% of ' + fmtBytes(s.details.casCapacityBytes);
    $('cassize').style.color = fill >= 90 ? 'var(--critical)' : '';
    $('buckets').textContent = s.details.bucketCount + ' buckets';
    globalExpirationS = s.expirationTimeSeconds || 0; // still needed: reduced-expiration highlight in the buckets table compares against it
  } else {
    $('cassize').textContent = '—';
    $('cascount').textContent = '';
  }

  let sentRate = 0, recvRate = 0, rpcRate = 0, stallRate = 0, cpuPct = -1, ioPct = -1, nicRates = null;
  if (prev) {
    const dt = (s.serverTimeMs - prev.serverTimeMs) / 1000;
    if (dt > 0) {
      sentRate = Math.max(0, (s.totalSentBytes - prev.totalSentBytes) / dt); // counters reset at maintenance; clamp
      recvRate = Math.max(0, (s.totalRecvBytes - prev.totalRecvBytes) / dt);
      rpcRate = Math.max(0, (s.rpcCount - prev.rpcCount) / dt);
      stallRate = Math.max(0, ((s.workerStalls || 0) - (prev.workerStalls || 0)) / dt);
      if (s.nicThrottles && prev.nicThrottles) {
        nicRates = {};
        for (const c of s.nicThrottles) {
          const p = prev.nicThrottles.find(x => x['if'] === c['if'] && x.name === c.name);
          if (p) nicRates[c.name] = (nicRates[c.name] || 0) + Math.max(0, (c.value - p.value) / dt);
        }
      }
    }
    const dTotal = (s.cpuTotal || 0) - (prev.cpuTotal || 0);
    if (dTotal > 0) {
      cpuPct = Math.max(0, Math.min(100, 100 * (dTotal - ((s.cpuIdle || 0) - (prev.cpuIdle || 0))) / dTotal));
      if (s.cpuIoWait !== undefined && prev.cpuIoWait !== undefined)
        ioPct = Math.max(0, Math.min(100, 100 * (s.cpuIoWait - prev.cpuIoWait) / dTotal));
    }
    const dFetch = Math.max(0, s.fetchCount - prev.fetchCount);
    const dHit = Math.max(0, s.hitCount - prev.hitCount);
    const nowT = Date.now();
    history.push({ t: nowT, sentRate, recvRate, dFetch, dHit });
    while (history.length && history[0].t < nowT - WINDOW_MS) history.shift(); // prune by time, not count
    if (history.length > MAX_SAMPLES) history.shift();
  }
  if (s.stallWork) {
    $('stallinfo').textContent = s.stallSamples
      ? fmtCount(s.stallSamples) + ' samples of busy workers taken while messages waited'
      : 'No stalls sampled yet. Sampling runs while this table is visible; leave it open until stalls appear on the RPC tile';
    const tbody = $('stalltable').querySelector('tbody');
    tbody.innerHTML = '';
    for (const t of s.stallWork.slice().sort((a, b) => b.c - a.c)) {
      const tr = document.createElement('tr');
      appendCells(tr, [['', t.n], ['num', fmtCount(t.c)]]);
      tbody.appendChild(tr);
    }
  }
  prev = s;
  $('sentrate').textContent = fmtBytes(sentRate) + '/s' + (s.peakSendBytesPerS ? ', peak ' + fmtBytes(s.peakSendBytesPerS) + '/s' : '');
  $('recvrate').textContent = fmtBytes(recvRate) + '/s' + (s.peakRecvBytesPerS ? ', peak ' + fmtBytes(s.peakRecvBytesPerS) + '/s' : '');
  $('rpc').textContent = fmtCount(s.rpcCount || 0);
  $('rpcrate').textContent = Math.round(rpcRate) + ' rpc/s';
  const depth = s.workerStallDepth || 0;
  $('rpcwaiting').textContent = depth + ' waiting (peak ' + (s.workerStallDepthPeak || 0) + ')';
  $('rpcwaiting').style.color = depth ? 'var(--critical)' : '';
  $('rpcstalls').textContent = Math.round(stallRate) + ' stalls/s';
  $('rpcstalls').style.color = stallRate ? 'var(--warning)' : '';
  $('cpu').textContent = cpuPct >= 0 ? Math.round(cpuPct) + '%' : '—';
  $('cpu').style.color = cpuPct > 90 ? 'var(--critical)' : (cpuPct > 75 ? 'var(--warning)' : '');
  if (s.cpuCount) $('cpucores').textContent = s.cpuCount + ' cores';
  $('iowait').textContent = s.cpuIoWait === undefined ? 'n/a' : (ioPct >= 0 ? Math.round(ioPct) + '%' : '—');
  $('iowait').style.color = ioPct > 20 ? 'var(--critical)' : (ioPct > 10 ? 'var(--warning)' : '');
  if (s.nicThrottles) {
    $('nictile').style.display = '';
    const totals = {};
    for (const c of s.nicThrottles)
      totals[c.name] = (totals[c.name] || 0) + c.value;
    const worstNow = nicRates ? Math.max(0, ...Object.values(nicRates)) : 0;
    $('nicthrottle').textContent = nicRates ? (worstNow ? fmtCount(Math.round(worstNow)) + ' drops/s' : 'none') : '—';
    $('nicthrottle').style.color = worstNow ? 'var(--critical)' : '';
    const short = n => n.replace('_allowance_exceeded', '');
    const parts = [];
    for (const k of Object.keys(totals))
      if (totals[k] || (nicRates && nicRates[k]))
        parts.push(short(k) + ' ' + (nicRates && nicRates[k] ? fmtCount(Math.round(nicRates[k])) + '/s, ' : '') + fmtCount(totals[k]) + ' total');
    $('nicdetail').textContent = parts.length ? parts.join(' · ') : 'no drops since boot';
  }
  if (secVisible('thru')) drawChart();
  if (secVisible('hit')) drawHitChart();
}
)UBAHTML"
R"UBAHTML(
function action(url, confirmMsg) {
  if (confirmMsg && !confirm(confirmMsg)) return;
  fetch(url).then(() => { pollClients(); pollBuckets(); pollMaintenance(); pollMetadata(); });
}

function appendCells(tr, cells) {
  for (const [cls, val] of cells) {
    const td = document.createElement('td');
    if (cls) td.className = cls;
    td.textContent = val;
    tr.appendChild(td);
  }
}

function flashChanged(tr, vals, prevVals, noFlashCols, firstCellIndex) {
  if (!prevVals) return;
  for (let i = 0; i < vals.length; ++i) {
    if (noFlashCols && noFlashCols.has(i)) continue;
    if (String(vals[i]) === String(prevVals[i])) continue;
    const td = tr.children[firstCellIndex + i];
    if (td) td.classList.add('flash'); // value changed since last poll
  }
}

function appendButton(tr, label, onclick) {
  const td = document.createElement('td');
  td.className = 'num';
  const btn = document.createElement('button');
  btn.className = 'act';
  btn.textContent = label;
  btn.onclick = onclick;
  td.appendChild(btn);
  tr.appendChild(td);
}

const selClients = new Set();
const selBuckets = new Set();
const selMetadata = new Set();
let lastClients = [];
let prevClientVals = new Map();
let prevBucketVals = new Map();
let prevMaintVals = new Map();
let lastBuckets = [];
let lastMetadata = [];
let lastBucketsJson = { total: 0, filtered: 0, agg: { keys: 0, entries: 0, entrySize: 0, overCap: 0, squeezed: 0, starved: 0 }, buckets: [] };

function appendCheckbox(tr, set, key, updateFn) {
  const td = document.createElement('td');
  td.className = 'chk';
  const cb = document.createElement('input');
  cb.type = 'checkbox';
  cb.checked = set.has(key);
  cb.onchange = () => { if (cb.checked) set.add(key); else set.delete(key); updateFn(); };
  td.appendChild(cb);
  tr.appendChild(td);
}

function updateClientsBulk() {
  $('clientsbulk').style.display = lastClients.some(c => selClients.has(c.id)) ? '' : 'none';
  $('clientsall').checked = lastClients.length > 0 && lastClients.every(c => selClients.has(c.id));
}

function updateMetadataBulk() {
  const anySelected = lastMetadata.some(m => selMetadata.has(m.key));
  $('metadatabulk').style.display = anySelected ? '' : 'none';
  $('metadatacopy').style.display = anySelected ? '' : 'none';
  $('metadataall').checked = lastMetadata.length > 0 && lastMetadata.every(m => selMetadata.has(m.key));
}

function updateBucketsBulk() {
  const anySelected = lastBuckets.some(b => selBuckets.has(b.id));
  $('bucketsmaintain').style.display = anySelected ? '' : 'none';
  $('bucketsdownload').style.display = anySelected ? '' : 'none';
  $('bucketsbulk').style.display = anySelected ? '' : 'none';
  $('bucketsall').checked = lastBuckets.length > 0 && lastBuckets.every(b => selBuckets.has(b.id));
}

function renderClients(clients) {
  lastClients = clients;
  for (const c of clients) {
    c.hitRate = c.fetchCount ? c.hitCount / c.fetchCount : -1;
    c.bytesPerStore = c.storeCount ? c.recvBytes / c.storeCount : -1;
    c.wndLimPct = c.busyUs ? c.rwndLimitedUs / c.busyUs : -1;
    c.bufLimPct = c.busyUs ? c.sndbufLimitedUs / c.busyUs : -1;
  }
  for (const key of [...selClients])
    if (!clients.some(c => c.id === key))
      selClients.delete(key);
  const sorted = sortRows('clientstable', clients);
  const tbody = $('clientstable').querySelector('tbody');
  tbody.innerHTML = '';
  $('empty').style.display = clients.length ? 'none' : 'block';
  const newPrev = new Map();
  for (const c of sorted) {
    const tr = document.createElement('tr');
    tr.dataset.cid = c.id; // jump target for client links in the errors table
    if (!c.active) tr.className = 'old';
    appendCheckbox(tr, selClients, c.id, updateClientsBulk);

    const vals = [
      c.id, c.hint || '—', c.version, c.readonly ? 'readonly' : 'read/write',
      fmtDur(c.connectedMs),
      c.active ? '—' : fmtWhen(c.disconnectedMs),
      c.tcpConnections,
      fmtCount(c.fetchCount), fmtCount(c.hitCount),
      c.fetchCount ? Math.round(100 * c.hitCount / c.fetchCount) + '%' : '—',
      fmtCount(c.storeCount), fmtBytes(c.sentBytes),
      fmtBytes(c.sendQueuePeakBytes || 0),
      fmtBytes(c.recvBytes),
      c.bytesPerStore < 0 ? '—' : fmtBytes(c.bytesPerStore),
      c.rttUs === undefined ? '—' : (c.rttUs / 1000).toFixed(1) + ' ms',
      c.mss === undefined ? '—' : c.mss,
      c.wndLimPct < 0 ? '—' : Math.round(100 * c.wndLimPct) + '%',
      c.bufLimPct < 0 ? '—' : Math.round(100 * c.bufLimPct) + '%',
      c.timestamps === undefined ? '—' : (c.timestamps ? 'on' : 'OFF'),
      c.retrans === undefined ? '—' : fmtCount(c.retrans),
      c.message || ''
    ];

    appendCells(tr, [['num', vals[0]]]);

    const hintTd = document.createElement('td');
    const url = (c.hint || '').match(/https?:\/\/\S+/);
    if (url) {
      const a = document.createElement('a');
      a.href = url[0];
      a.target = '_blank';
      const rest = c.hint.replace(url[0], '').trim();
      a.textContent = rest || new URL(url[0]).hostname;
      hintTd.appendChild(a);
    } else {
      hintTd.textContent = vals[1];
    }
    tr.appendChild(hintTd);

    appendCells(tr, [
      ['num', vals[2]], ['', vals[3]], ['num', vals[4]], ['num', vals[5]], ['num', vals[6]],
      ['num', vals[7]], ['num', vals[8]], ['num', vals[9]], ['num', vals[10]], ['num', vals[11]], ['num', vals[12]],
      ['num', vals[13]], ['num', vals[14]], ['num', vals[15]], ['num', vals[16]], ['num', vals[17]], ['num', vals[18]], ['', vals[19]],
      ['num', vals[20]], ['', vals[21]]
    ]);
    if (c.active)
      appendButton(tr, 'Disconnect', () => action('/api/client/disconnect?' + c.id, 'Disconnect client ' + c.id + ' (' + (c.hint || 'no hint') + ')?'));
    else
      appendButton(tr, 'Remove', () => action('/api/client/remove?' + c.id));
    tbody.appendChild(tr);

    const key = c.id + (c.active ? 'a' : 'o');
    flashChanged(tr, vals, prevClientVals.get(key), new Set([4, 5, 15]), 1); // session/disconnected/rtt change every poll
    newPrev.set(key, vals);
  }
  prevClientVals = newPrev;
  updateClientsBulk();
}

let globalExpirationS = 0; // configured expiration from status; buckets forced below it get a highlighted Expiration cell

const sortState = {
  bucketstable: { key: 'lastUsedMs', dir: 1 }, // most recently used first; the server sorts and truncates, this state feeds the query
  clientstable: { key: null, dir: 1 },
  mainttable: { key: null, dir: 1 }
};

function sortRows(tableId, rows) {
  const st = sortState[tableId];
  const UP = String.fromCharCode(9650), DOWN = String.fromCharCode(9660);
  document.querySelectorAll('#' + tableId + ' th.sort').forEach(th => {
    const base = th.textContent.replace(new RegExp(' [' + UP + DOWN + ']$'), '');
    th.textContent = base + (th.dataset.key === st.key ? (st.dir === 1 ? ' ' + UP : ' ' + DOWN) : '');
  });
  if (!st.key) return rows;
  return rows.slice().sort((a, b) => {
    let av = a[st.key], bv = b[st.key];
    if (av === undefined || av === null) av = 0;
    if (bv === undefined || bv === null) bv = 0;
    if (typeof av === 'string' && isNaN(Number(av))) return String(av).localeCompare(String(bv)) * st.dir;
    return (Number(av) - Number(bv)) * st.dir;
  });
}

function initSort(tableId, rerender) {
  document.querySelectorAll('#' + tableId + ' th.sort').forEach(th => {
    th.onclick = () => {
      const st = sortState[tableId];
      if (st.key === th.dataset.key)
        st.dir = -st.dir; // clicking the sorting column flips direction; a new column keeps it
      else
        st.key = th.dataset.key;
      rerender();
    };
  });
}

)UBAHTML"
R"UBAHTML(const bucketMenu = $('bucketMenu');
let bucketMenuId = null;
function closeBucketMenu() { bucketMenu.style.display = 'none'; bucketMenuId = null; }
document.addEventListener('click', () => closeBucketMenu());
document.addEventListener('keydown', e => { if (e.key === 'Escape') closeBucketMenu(); });
bucketMenu.querySelector('[data-act="copy"]').onclick = async () => {
  if (bucketMenuId == null) return;
  const id = bucketMenuId;
  closeBucketMenu();
  try {
    const text = await (await fetch('/api/bucket/metadata?' + id)).text();
    await navigator.clipboard.writeText(text);
  } catch (e) {}
};
bucketMenu.querySelector('[data-act="clear"]').onclick = async () => {
  if (bucketMenuId == null) return;
  const id = bucketMenuId;
  closeBucketMenu();
  if (!confirm('Clear all metadata on bucket ' + id + '?')) return;
  await fetch('/api/bucket/metadata/clear?' + id);
  pollBuckets();
};

function renderBuckets(j) { // {total, filtered, agg, buckets} - server already filtered, sorted and truncated
  lastBucketsJson = j;
  const shown = j.buckets;
  lastBuckets = shown;
  for (const key of [...selBuckets])
    if (!shown.some(b => b.id === key))
      selBuckets.delete(key);
  const a = j.agg;
  $('bucketsagg').textContent = j.total + ' buckets · ' + fmtCount(a.keys) + ' keys · ' + fmtCount(a.entries) + ' entries · ' + fmtBytes(a.entrySize) + ' entry data · ' +
    a.overCap + ' over cap · ' + a.squeezed + ' squeezed (24h) · ' + a.starved + ' waiting on full maintenance';
  sortRows('bucketstable', []); // header arrows only; row order comes from the server
  const tbody = $('bucketstable').querySelector('tbody');
  tbody.innerHTML = '';
  $('bucketsempty').style.display = j.total ? 'none' : 'block';
  const shownDiv = $('bucketsshown');
  shownDiv.style.display = shown.length < j.total ? 'block' : 'none';
  if (shown.length < j.total)
    shownDiv.textContent = 'showing ' + shown.length + ' of ' + j.total + ($('bucketsproblems').checked ? ' (' + j.filtered + ' with problems)' : '');
  const newPrev = new Map();
  for (const b of shown) {
    const tr = document.createElement('tr');
    tr.dataset.bidx = b.index; // jump target for bucket links in the errors table (log lines use the bucket index)
    appendCheckbox(tr, selBuckets, b.id, updateBucketsBulk);
    let lastMaint = b.inMaintenance ? 'running now' : (b.lastFullMaintenanceMs ? fmtDur(b.lastFullMaintenanceMs) + ' ago' : 'never');
    const fullStarved = !b.inMaintenance && b.fullWantedForMs; // dirty/overflowing but clients keep it from compacting/saving
    if (fullStarved)
      lastMaint += ' (waiting ' + fmtDur(b.fullWantedForMs) + ')';
    let retention = b.retentionMs ? fmtDur(b.retentionMs) : '—';
    const squeezed = b.squeezeCount && b.squeezeMs < 86400000; // overflow squeeze sacrificed entries within the last day - Retention is an enforced floor, not just hotness
    if (squeezed)
      retention += ' (trimmed ' + fmtCount(b.squeezeCount) + ')';
    else if (b.retentionMs && !b.everExpired)
      retention += ' (no removals)'; // nothing age-deleted since boot; the number is just the oldest untouched entry, not an enforced floor
    const expirationReduced = b.expirationS && globalExpirationS && b.expirationS < globalExpirationS;
    let lastClient = b.lastClient || '—', clientLink = null;
    if (b.lastClientName) {
      const m = b.lastClientName.match(/^(https?:\/\/\S+)\s+\((.+)\)\s*$/); // UbaVisualizer convention: "url (name)" collapses to a link labeled name
      if (m) { clientLink = m[1]; lastClient = m[2]; }
      else lastClient = b.lastClientName;
    }
    const vals = [
      b.index, b.id + ' (' + (Number(b.id) % 4294967296) + ')', b.version, fmtCount(b.keys), fmtCount(b.entries), fmtBytes(b.entrySize),
      fmtCount(b.pathCount), fmtBytes(b.pathSize), fmtCount(b.keyCount), fmtBytes(b.keySize),
      (b.usedIsSave ? 'saved ' : '') + fmtDur(b.lastUsedMs) + ' ago', lastMaint, retention, b.expirationS ? fmtDur(b.expirationS * 1000) : '—', b.used, b.metadataCount || 0,
      lastClient, fmtBytes(b.storedBytes || 0), fmtBytes(b.largestEntryBytes || 0)
    ];
    appendCells(tr, [
      ['num', vals[0]], ['num', vals[1]], ['num', vals[2]], ['num', vals[3]], ['num', vals[4]],
      ['num', vals[5]], ['num', vals[6]], ['num', vals[7]], ['num', vals[8]], ['num', vals[9]],
      ['num', vals[10]], ['num', vals[11]], ['num', vals[12]], ['num', vals[13]], ['num', vals[14]],
      ['num', vals[15]], ['num', vals[16]], ['num', vals[17]], ['num', vals[18]]
    ]);
    if (expirationReduced) tr.cells[14].style.color = 'var(--warning)'; // cell 0 is the checkbox
    if (fullStarved && b.overCap) tr.cells[12].style.color = 'var(--warning)'; // waiting to save is routine; waiting while over capacity is the warning
    if (squeezed) tr.cells[13].style.color = 'var(--warning)';
    if (clientLink) {
      const td = tr.cells[17];
      td.textContent = '';
      const a = document.createElement('a');
      a.href = clientLink; a.target = '_blank'; a.rel = 'noreferrer'; a.textContent = lastClient;
      td.appendChild(a);
    }
    if (b.inMaintenance) tr.style.opacity = '0.6';
    if (b.metadataCount) {
      const metaCell = tr.cells[16]; // checkbox + 15 preceding data cells
      metaCell.classList.add('metaclick');
      metaCell.title = 'Loading…';
      let metaLoaded = false;
      metaCell.onmouseenter = async () => {
        if (metaLoaded) return;
        metaLoaded = true;
        try {
          metaCell.title = (await (await fetch('/api/bucket/metadata?' + b.id)).text()).trim() || 'No metadata';
        } catch (e) { metaLoaded = false; metaCell.title = 'Failed to load metadata'; }
      };
      metaCell.onclick = e => {
        bucketMenuId = b.id;
        bucketMenu.style.left = e.clientX + 'px';
        bucketMenu.style.top = e.clientY + 'px';
        bucketMenu.style.display = 'block';
        e.stopPropagation();
      };
    }
    tbody.appendChild(tr);

    flashChanged(tr, vals, prevBucketVals.get(b.id), new Set([10, 11, 12]), 1); // last used / last maintenance / retention tick every poll

    newPrev.set(b.id, vals);
  }
  prevBucketVals = newPrev;
  updateBucketsBulk();
}

$('clientsall').onchange = () => {
  if ($('clientsall').checked) lastClients.forEach(c => selClients.add(c.id));
  else selClients.clear();
  renderClients(lastClients);
};

initSort('bucketstable', () => pollBuckets()); // sort lives server-side; a header click refetches
initSort('clientstable', () => renderClients(lastClients));
initSort('mainttable', () => renderMaintenance(lastMaintenance));

$('bucketscount').onchange = () => pollBuckets();
$('bucketsproblems').onchange = () => pollBuckets();

$('timemode').onchange = () => {
  timeMode = $('timemode').value;
  renderClients(lastClients);
  renderMaintenance(lastMaintenance);
};

$('bucketsall').onchange = () => {
  if ($('bucketsall').checked) lastBuckets.forEach(b => selBuckets.add(b.id));
  else selBuckets.clear();
  renderBuckets(lastBucketsJson);
};

$('metadataall').onchange = () => {
  if ($('metadataall').checked) lastMetadata.forEach(m => selMetadata.add(m.key));
  else selMetadata.clear();
  renderMetadata(lastMetadata);
};

$('metadatabulk').onclick = async () => {
  const selected = lastMetadata.filter(m => selMetadata.has(m.key));
  if (!confirm('Delete ' + selected.length + ' metadata key(s)?')) return;
  for (const m of selected) await fetch('/api/metadata/delete?' + m.key);
  selMetadata.clear();
  pollMetadata();
};

$('metadatacopy').onclick = async () => {
  const selected = lastMetadata.filter(m => selMetadata.has(m.key));
  const text = selected.map(m => m.key + '=' + m.value).join('\n');
  try { await navigator.clipboard.writeText(text); } catch (e) {}
};

$('clientsbulk').onclick = async () => {
  const selected = lastClients.filter(c => selClients.has(c.id));
  const actives = selected.filter(c => c.active);
  const olds = selected.filter(c => !c.active);
  if (!confirm('Disconnect ' + actives.length + ' active and remove ' + olds.length + ' old client(s)?')) return;
  for (const c of actives) await fetch('/api/client/disconnect?' + c.id);
  for (const c of olds) await fetch('/api/client/remove?' + c.id);
  selClients.clear();
  pollClients();
};

$('bucketsbulk').onclick = async () => {
  const selected = lastBuckets.filter(b => selBuckets.has(b.id));
  if (!confirm('Delete ' + selected.length + ' bucket(s)? This forces maintenance, which disconnects all clients.')) return;
  await fetch('/api/bucket/delete?' + selected.map(b => b.id).join(','));
  selBuckets.clear();
  pollBuckets();
  pollMaintenance();
};

$('bucketsmaintain').onclick = async () => {
  const selected = lastBuckets.filter(b => selBuckets.has(b.id));
  await fetch('/api/bucket/maintenance?' + selected.map(b => b.id).join(','));
  pollBuckets();
  pollMaintenance();
};

$('bucketsdownload').onclick = () => {
  const selected = lastBuckets.filter(b => selBuckets.has(b.id));
  for (const b of selected) {
    const a = document.createElement('a');
    a.href = '/api/bucket/download?' + b.id;
    a.download = 'bucket_' + b.id;
    a.click();
  }
};

)UBAHTML"
R"UBAHTML(const canvas = $('chart');
const ctx = canvas.getContext('2d');
let hoverT = null;

function chartGeometry() {
  const dpr = window.devicePixelRatio || 1;
  const w = canvas.clientWidth, h = canvas.clientHeight;
  if (canvas.width !== w * dpr || canvas.height !== h * dpr) {
    canvas.width = w * dpr;
    canvas.height = h * dpr;
  }
  ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
  return { w, h, padL: 54, padR: 8, padT: 6, padB: 6 };
}

function drawChart() {
  const g = chartGeometry();
  ctx.clearRect(0, 0, g.w, g.h);
  const plotW = g.w - g.padL - g.padR, plotH = g.h - g.padT - g.padB;
  const style = getComputedStyle(document.documentElement);

  let maxRate = 1024; // floor of 1 KB/s so an idle chart still has a scale
  for (const p of history) maxRate = Math.max(maxRate, p.sentRate, p.recvRate);

  ctx.strokeStyle = style.getPropertyValue('--grid').trim();
  ctx.fillStyle = style.getPropertyValue('--muted').trim();
  ctx.font = '11px system-ui, sans-serif';
  ctx.lineWidth = 1;
  for (let i = 0; i <= 2; ++i) {
    const y = g.padT + plotH - (plotH * i / 2);
    ctx.beginPath();
    ctx.moveTo(g.padL, y + 0.5);
    ctx.lineTo(g.w - g.padR, y + 0.5);
    ctx.stroke();
    ctx.fillText(fmtBytes(maxRate * i / 2) + '/s', 4, y + (i ? 10 : -2));
  }

  const nowT = Date.now();
  const x = t => g.padL + plotW * (1 - (nowT - t) / WINDOW_MS); // time-based: right edge = now, left = now-WINDOW_MS
  const y = v => g.padT + plotH - plotH * (v / maxRate);
  const drawSeries = (key, color) => {
    ctx.strokeStyle = color;
    ctx.lineWidth = 2;
    ctx.lineJoin = 'round';
    ctx.beginPath();
    history.forEach((p, i) => i ? ctx.lineTo(x(p.t), y(p[key])) : ctx.moveTo(x(p.t), y(p[key])));
    ctx.stroke();
  };
  drawSeries('sentRate', style.getPropertyValue('--sent').trim());
  drawSeries('recvRate', style.getPropertyValue('--recv').trim());

  if (hoverT !== null) {
    let p = null, best = 1e18;
    for (const s of history) { const d = Math.abs(s.t - hoverT); if (d < best) { best = d; p = s; } }
    if (p) {
      ctx.strokeStyle = style.getPropertyValue('--baseline').trim();
      ctx.beginPath();
      ctx.moveTo(x(p.t) + 0.5, g.padT);
      ctx.lineTo(x(p.t) + 0.5, g.padT + plotH);
      ctx.stroke();
      for (const [key, color] of [['sentRate', '--sent'], ['recvRate', '--recv']]) {
        ctx.fillStyle = style.getPropertyValue(color).trim();
        ctx.beginPath();
        ctx.arc(x(p.t), y(p[key]), 4, 0, Math.PI * 2);
        ctx.fill();
        ctx.strokeStyle = style.getPropertyValue('--surface').trim();
        ctx.lineWidth = 2;
        ctx.stroke();
      }
    }
  }
}

const hitCanvas = $('hitchart');
const hitCtx = hitCanvas.getContext('2d');

function drawHitChart() {
  const dpr = window.devicePixelRatio || 1;
  const w = hitCanvas.clientWidth, h = hitCanvas.clientHeight;
  if (hitCanvas.width !== w * dpr || hitCanvas.height !== h * dpr) {
    hitCanvas.width = w * dpr;
    hitCanvas.height = h * dpr;
  }
  hitCtx.setTransform(dpr, 0, 0, dpr, 0, 0);
  const padL = 54, padR = 8, padT = 6, padB = 6;
  hitCtx.clearRect(0, 0, w, h);
  const plotW = w - padL - padR, plotH = h - padT - padB;
  const style = getComputedStyle(document.documentElement);

  hitCtx.strokeStyle = style.getPropertyValue('--grid').trim();
  hitCtx.fillStyle = style.getPropertyValue('--muted').trim();
  hitCtx.font = '11px system-ui, sans-serif';
  hitCtx.lineWidth = 1;
  for (let i = 0; i <= 2; ++i) {
    const gy = padT + plotH - (plotH * i / 2);
    hitCtx.beginPath();
    hitCtx.moveTo(padL, gy + 0.5);
    hitCtx.lineTo(w - padR, gy + 0.5);
    hitCtx.stroke();
    hitCtx.fillText((50 * i) + '%', 4, gy + (i ? 10 : -2));
  }

  // hit% smoothed over a fixed time window per point (time-based so it's stable across poll rates)
  const pts = history.map((p, i) => {
    let fetches = 0, hits = 0;
    for (let j = i; j >= 0 && history[j].t > p.t - HITWIN_MS; --j) {
      fetches += history[j].dFetch || 0;
      hits += history[j].dHit || 0;
    }
    return fetches ? 100 * hits / fetches : null;
  });

  const nowT = Date.now();
  const x = t => padL + plotW * (1 - (nowT - t) / WINDOW_MS);
  const y = v => padT + plotH - plotH * (v / 100);
  hitCtx.strokeStyle = style.getPropertyValue('--sent').trim();
  hitCtx.lineWidth = 2;
  hitCtx.lineJoin = 'round';
  hitCtx.beginPath();
  let started = false;
  pts.forEach((pct, i) => {
    if (pct === null) { started = false; return; } // gap only when no fetches in the whole window
    if (started) hitCtx.lineTo(x(history[i].t), y(pct));
    else hitCtx.moveTo(x(history[i].t), y(pct));
    started = true;
  });
  hitCtx.stroke();
}

canvas.addEventListener('mousemove', e => {
  if (history.length < 2) return;
  const rect = canvas.getBoundingClientRect();
  const g = chartGeometry();
  const plotW = g.w - g.padL - g.padR;
  const frac = Math.max(0, Math.min(1, (e.clientX - rect.left - g.padL) / plotW));
  hoverT = Date.now() - (1 - frac) * WINDOW_MS; // pixel -> time
  let p = null, best = 1e18;
  for (const s of history) { const d = Math.abs(s.t - hoverT); if (d < best) { best = d; p = s; } }
  const tip = $('tooltip');
  if (p) {
    tip.style.display = 'block';
    tip.textContent = fmtBytes(p.sentRate) + '/s sent, ' + fmtBytes(p.recvRate) + '/s received';
    tip.style.left = Math.min(e.clientX - rect.left + 14, rect.width - 200) + 'px';
    tip.style.top = '30px';
  }
  drawChart();
});
canvas.addEventListener('mouseleave', () => {
  hoverT = null;
  $('tooltip').style.display = 'none';
  drawChart();
});

function showError(message) {
  const banner = $('errbanner');
  banner.textContent = '⚠ ' + message;
  banner.classList.add('show');
  document.body.classList.add('stale');
}

async function poll() {
  try {
    const response = await fetch('/api/stats' + (secVisible('stalls') ? '?stalls' : '')); // stall sampling only enabled server-side while its table shows
    const stats = await response.json();
    if (!stats.available)
      return showError(stats.error || 'Cache server unavailable');
    render(stats);
  } catch (e) {
    showError('No response (' + (e.message || e) + ')');
  }
}

let lastMaintenance = [];

function renderMaintenance(rows) {
  lastMaintenance = rows;
  const sorted = sortRows('mainttable', rows);
  const tbody = $('mainttable').querySelector('tbody');
  tbody.innerHTML = '';
  $('maintempty').style.display = rows.length ? 'none' : 'block';
  const newPrev = new Map();
  for (const m of sorted) {
    const tr = document.createElement('tr');
    const vals = [
      fmtWhen(m.agoMs), m.bucket !== undefined ? m.bucket : 'all', m.durationMs < 1000 ? m.durationMs + 'ms' : fmtDur(m.durationMs),
      fmtCount(m.entriesAdded), fmtCount(m.overwritten || 0), fmtBytes(m.addedBytes || 0), fmtCount(m.deletedCas), fmtCount(m.deletedEntries), fmtCount(m.expired), fmtCount(m.corrupt || 0),
      fmtCount(m.casCount) + ' (' + fmtBytes(m.casTotalBytes) + ')', fmtCount(m.entries),
      m.oldestMs ? fmtDur(m.oldestMs) : '—', m.unusedMs ? fmtDur(m.unusedMs) : '—'
    ];
    appendCells(tr, vals.map((v, i) => ['num', v]));
    if (m.corrupt) tr.cells[9].style.color = 'var(--warning)'; // this run found and dropped corrupt entries - the Maintain button's "did it fix something" signal
    tbody.appendChild(tr);

    // keyed by the server-side run id - rows shift as new runs prepend, so index-keyed comparison
    // would flash the entire table on every new run
    if (prevMaintVals.has(m.id))
      flashChanged(tr, vals, prevMaintVals.get(m.id), new Set([0]), 0); // 'when' ticks every poll
    newPrev.set(m.id, vals);
  }
  prevMaintVals = newPrev;
}

// Tables poll on their own slower cadences to keep network traffic down
async function pollClients() {
  if (!secVisible('clients')) return;
  try {
    const j = await (await fetch('/api/clients?' + $('histcount').value)).json();
    if (j.maintenance) return;
    // Active clients are always shown; fill the remaining rows up to "Last x" with the most recently disconnected
    const active = j.clients.filter(c => c.active);
    const history = j.clients.filter(c => !c.active).slice(0, Math.max(0, ($('histcount').value | 0) - active.length));
    renderClients(active.concat(history));
  } catch (e) {}
}
$('histcount').onchange = () => pollClients();
async function pollBuckets() {
  if (!secVisible('buckets')) return;
  try {
    const st = sortState.bucketstable;
    const j = await (await fetch('/api/buckets?count=' + $('bucketscount').value + '&sort=' + (st.key || 'lastUsedMs') + '&dir=' + st.dir + '&problems=' + ($('bucketsproblems').checked ? 1 : 0))).json();
    if (!j.maintenance) renderBuckets(j);
  } catch (e) {}
}
async function pollMaintenance() {
  if (!secVisible('maint')) return;
  try {
    const j = await (await fetch('/api/maintenance?' + $('maintcount').value)).json();
    renderMaintenance(j.maintenance);
  } catch (e) {}
}
$('maintcount').onchange = () => pollMaintenance();

// Reveal a collapsed section, refresh it and flash the row matching sel. Used by the client/bucket
// links in the errors table. Clients fall off the history window, so retry with the largest one
function revealSec(k) {
  if (secVisible(k)) return;
  secHidden.delete(k);
  localStorage.setItem('ubaSecHidden', JSON.stringify([...secHidden]));
  document.querySelectorAll('h2[data-sec="' + k + '"]').forEach(applySec);
}
async function jumpToRow(sec, pollFn, sel) {
  revealSec(sec);
  await pollFn();
  let tr = document.querySelector(sel);
  if (!tr && sec === 'clients' && $('histcount').value !== '200') {
    $('histcount').value = '200';
    await pollFn();
    tr = document.querySelector(sel);
  }
  if (!tr && sec === 'buckets' && ($('bucketscount').value !== '0' || $('bucketsproblems').checked)) {
    $('bucketscount').value = '0'; // target may be truncated or filtered out server-side; widen and refetch
    $('bucketsproblems').checked = false;
    await pollFn();
    tr = document.querySelector(sel);
  }
  if (!tr) return;
  tr.scrollIntoView({ block: 'center' });
  tr.classList.add('hilite');
}
)UBAHTML"
R"UBAHTML(function appendClientBucketLinks(td, text) { // linkifies "Client 42" / "bucket 7" to their table rows
  const re = /\b([Cc]lient|[Bb]ucket) (\d+)\b/g;
  let last = 0;
  for (let m; (m = re.exec(text));) {
    td.appendChild(document.createTextNode(text.slice(last, m.index)));
    const a = document.createElement('a');
    a.textContent = m[0];
    a.href = 'javascript:;';
    const id = m[2];
    if (m[1].toLowerCase() === 'client')
      a.onclick = () => jumpToRow('clients', pollClients, '#clientstable tbody tr[data-cid="' + id + '"]');
    else
      a.onclick = () => jumpToRow('buckets', pollBuckets, '#bucketstable tbody tr[data-bidx="' + id + '"]');
    td.appendChild(a);
    last = m.index + m[0].length;
  }
  td.appendChild(document.createTextNode(text.slice(last)));
}
function appendLinkedMessage(tr, text) {
  const td = document.createElement('td');
  const urlRe = /(https?:\/\/\S+)\s+\(([^()]+)\)/g; // client hints appear as "url (name)" - collapse to a link labeled name, same convention as the Last client column
  let last = 0;
  for (let m; (m = urlRe.exec(text));) {
    appendClientBucketLinks(td, text.slice(last, m.index));
    const a = document.createElement('a');
    a.href = m[1]; a.target = '_blank'; a.rel = 'noreferrer'; a.textContent = m[2];
    td.appendChild(a);
    last = m.index + m[0].length;
  }
  appendClientBucketLinks(td, text.slice(last));
  tr.appendChild(td);
}
const selErrors = new Set();
let lastErrors = [];
function errKey(r) { return (r.error ? '1' : '0') + r.text; } // no stable id in the ring buffer; message identity is the best available key
function updateErrorsBulk() {
  $('errcopy').style.display = selErrors.size ? '' : 'none';
  $('errall').checked = lastErrors.length > 0 && lastErrors.every(r => selErrors.has(errKey(r)));
}
function renderErrors(rows) {
  lastErrors = rows;
  for (const k of [...selErrors])
    if (!rows.some(r => errKey(r) === k))
      selErrors.delete(k);
  const tbody = $('errtable').querySelector('tbody');
  tbody.innerHTML = '';
  $('errempty').style.display = rows.length ? 'none' : 'block';
  for (const r of rows) {
    const tr = document.createElement('tr');
    if (r.error) tr.style.color = '#e66';
    appendCheckbox(tr, selErrors, errKey(r), updateErrorsBulk);
    appendCells(tr, [['num', fmtWhen(r.agoMs)], ['', r.error ? 'Error' : 'Warning']]);
    appendLinkedMessage(tr, r.text);
    tbody.appendChild(tr);
  }
  updateErrorsBulk();
}
async function pollErrors() {
  if (!secVisible('errors')) return;
  try {
    const j = await (await fetch('/api/errors?' + $('errcount').value)).json();
    renderErrors(j.errors);
  } catch (e) {}
}
function renderMetadata(list) {
  lastMetadata = list;
  for (const key of [...selMetadata])
    if (!list.some(m => m.key === key))
      selMetadata.delete(key);
  const tbody = $('metadatatable').querySelector('tbody');
  tbody.innerHTML = '';
  for (const m of list) {
    const tr = document.createElement('tr');
    appendCheckbox(tr, selMetadata, m.key, updateMetadataBulk);
    appendCells(tr, [['', m.key], ['', m.value]]);
    appendButton(tr, 'Delete', () => action('/api/metadata/delete?' + m.key, 'Delete metadata key "' + m.key + '"?'));
    tbody.appendChild(tr);
  }
  updateMetadataBulk();
}
async function pollMetadata() {
  if (!secVisible('metadata')) return;
  try {
    const j = await (await fetch('/api/metadata')).json();
    renderMetadata(j.metadata);
  } catch (e) {}
}
$('errcount').onchange = () => pollErrors();
$('errall').onchange = () => {
  if ($('errall').checked) lastErrors.forEach(r => selErrors.add(errKey(r)));
  else selErrors.clear();
  renderErrors(lastErrors);
};
$('errcopy').onclick = async () => {
  const rows = lastErrors.filter(r => selErrors.has(errKey(r)));
  const text = rows.map(r => '[' + (r.error ? 'Error' : 'Warning') + '] ' + r.text).join('\n');
  try { await navigator.clipboard.writeText(text); } catch (e) {}
};
$('errclear').onclick = async () => {
  if (!confirm('Clear all warnings/errors history?')) return;
  await fetch('/api/errors/clear');
  selErrors.clear();
  pollErrors();
};
$('runmaint').onclick = () => action('/api/maintenance/run', 'Queue maintenance for all buckets? Idle buckets run right away; buckets in use run as soon as their last client disconnects. No clients are disconnected.');
$('validatecas').onclick = () => action('/api/cas/validate', 'Validate all cas content? Runs in the background on the next poll; clients stay connected. Can take a while on a big cas db. Normalized entries are skipped.');
$('deletebadcas').onclick = () => action('/api/cas/deletebad', 'Delete the bad cas files found by the last validation? Cache entries referencing them are cleaned up at each bucket\'s next maintenance.');
$('downloadcas').onclick = () => {
  const key = prompt('Cas key to download (40 hex chars, compression flag is tried both ways):');
  if (!key) return;
  const a = document.createElement('a');
  a.href = '/api/cas/download?' + key.trim();
  a.download = 'cas_' + key.trim();
  a.click();
};
$('deletecas').onclick = async () => {
  const key = prompt('Cas key to DELETE (40 hex chars, compression flag is tried both ways):');
  if (!key) return;
  const r = await fetch('/api/cas/delete?' + key.trim());
  alert(await r.text());
};

async function loadSettings() { // static; fetched once
  try {
    const j = await (await fetch('/api/settings')).json();
    const fill = (tableId, rows) => {
      const tbody = $(tableId).querySelector('tbody');
      tbody.innerHTML = '';
      for (const s of rows || []) {
        const tr = document.createElement('tr');
        appendCells(tr, [['', s.name], ['', s.value], ['', s.desc]]);
        tbody.appendChild(tr);
      }
    };
    fill('settingstable', j.settings);
    fill('envtable', j.environment);
  } catch (e) {}
}
loadSettings();

// flash tile values that actually changed; skip fields that tick every second
const noFlashTiles = new Set(['uptime', 'lastmnt', 'casvalid']);
const tileObserver = new MutationObserver(muts => {
  for (const m of muts) {
    const el = m.target.nodeType === 3 ? m.target.parentElement : m.target;
    let oldText = null;
    if (m.type === 'characterData') oldText = m.oldValue;
    else if (m.type === 'childList' && m.removedNodes.length === 1 && m.removedNodes[0].nodeType === 3) oldText = m.removedNodes[0].data;
    else continue;
    if (!el || oldText === null || oldText === el.textContent) continue;
    if (!el.classList || (!el.classList.contains('value') && !el.classList.contains('sub'))) continue;
    if (noFlashTiles.has(el.id)) continue;
    el.classList.remove('flash');
    void el.offsetWidth; // restart animation
    el.classList.add('flash');
  }
});
tileObserver.observe($('tiles'), { subtree: true, childList: true, characterData: true, characterDataOldValue: true });

// Sections collapse by clicking their heading (controls in the heading excluded). Hidden set persists
// per browser; pollers skip fetching for hidden sections. Stall breakdown, maintenance history and buckets
// start hidden. Stall sampling only runs server-side while its table shows (poll() adds ?stalls)
const secRefresh = { stalls: () => poll(), clients: () => pollClients(), buckets: () => pollBuckets(), maint: () => pollMaintenance(), errors: () => pollErrors(), metadata: () => pollMetadata(), thru: () => drawChart(), hit: () => drawHitChart() };
function applySec(h2) {
  const hide = !secVisible(h2.dataset.sec);
  h2.querySelector('.tgl').textContent = hide ? '\u25B8' : '\u25BE'; // right/down triangle
  for (let el = h2.nextElementSibling; el && el.tagName !== 'H2'; el = el.nextElementSibling)
    el.style.display = hide ? 'none' : '';
}
document.querySelectorAll('h2[data-sec]').forEach(h2 => {
  const t = document.createElement('span');
  t.className = 'tgl';
  h2.insertBefore(t, h2.firstChild);
  h2.addEventListener('click', e => {
    if (e.target.closest('select,button,input,a')) return;
    const k = h2.dataset.sec;
    secHidden.has(k) ? secHidden.delete(k) : secHidden.add(k);
    localStorage.setItem('ubaSecHidden', JSON.stringify([...secHidden]));
    applySec(h2);
    if (secVisible(k) && secRefresh[k]) secRefresh[k]();
  });
  applySec(h2);
});

// each poller has its own rate dropdown; changing one reschedules only that timer
function bindRate(selId, fn) {
  const sel = $(selId);
  let timer = setInterval(fn, Number(sel.value));
  sel.onchange = () => { clearInterval(timer); timer = setInterval(fn, Number(sel.value)); fn(); };
  fn(); // initial fetch so nothing is blank until the first interval
}
bindRate('pollrate', poll);
bindRate('clientsrate', pollClients);
bindRate('bucketsrate', pollBuckets);
bindRate('maintrate', pollMaintenance);
bindRate('errrate', pollErrors);
bindRate('metadatarate', pollMetadata);
pollClients();
pollBuckets();
pollMaintenance();
window.addEventListener('resize', () => { drawChart(); drawHitChart(); });
</script>
</body>
</html>
)UBAHTML";
}
