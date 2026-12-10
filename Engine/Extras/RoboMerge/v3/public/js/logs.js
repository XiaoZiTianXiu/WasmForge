// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// Log viewer. The server decides which bots, nodes and edges appear in the
// dropdowns and which lines come back; this page only displays them. Every
// value is written with .text(), never interpolated into HTML.

const LOG_LEVELS = ['error', 'warn', 'info', 'troubleshoot', 'verbose', 'debug', 'silly'];
const ALL_SOURCE = '';
const SERVER_SOURCE = '\u0000server';
const POLL_MS = 3000;
const SOURCES_RETRY_MS = 9000;
const SOURCES_REFRESH_MS = 60000;
const PAGE_LINES = 500;
const MAX_DISPLAYED_LINES = 5000;

const logState = {
	sources: null,
	cursor: undefined,
	epoch: undefined,
	timer: null,
	generation: 0,   // bumped on every selection change so late replies are dropped
	noSources: false,
	backgroundRefreshing: false,
	displayed: 0,
	levels: LOG_LEVELS   // the levels the server is currently logging, so the only ones worth offering
};

function showLogMessage(text, isError) {
	const $msg = $('#logMessage').empty();
	if (!text) {
		return;
	}
	$('<div>')
		.addClass(isError ? 'alert alert-danger' : 'alert alert-info')
		.attr('role', 'alert')
		.text(text)
		.appendTo($msg);
}

function fillSelect($select, options, selected) {
	$select.empty();
	options.forEach(o => $('<option>').attr('value', o.value).text(o.label).appendTo($select));
	// the server matches names without regard to case, so a name from the URL may differ in case
	const match = selected === undefined || selected === null ? undefined
		: options.find(o => o.value.toLowerCase() === selected.toLowerCase());
	if (match) {
		$select.val(match.value);
	}
}

function currentSource() {
	return $('#logSource').val();
}

function isServerSource() {
	return currentSource() === SERVER_SOURCE;
}

function currentBot() {
	return (logState.sources && logState.sources.bots || []).find(b => b.name === currentSource());
}

function refreshNodeOptions(selected) {
	const bot = currentBot();
	const options = [{ value: '', label: 'All nodes' }];
	if (bot) {
		bot.nodes.forEach(n => options.push({ value: n.name, label: n.displayName || n.name }));
	}
	fillSelect($('#logNode'), options, selected);
	$('#logNode').prop('disabled', !bot);
}

function refreshEdgeOptions(selected) {
	const bot = currentBot();
	const node = bot && bot.nodes.find(n => n.name === $('#logNode').val());
	const options = [{ value: '', label: 'All edges' }];
	if (node) {
		// an edge is the node it flows to, so it is labelled the way that node is
		node.edges
			.map(e => {
				const target = bot.nodes.find(n => n.name === e);
				return { value: e, label: target && target.displayName || e };
			})
			.sort((a, b) => a.label.localeCompare(b.label))
			.forEach(o => options.push(o));
	}
	fillSelect($('#logEdge'), options, selected);
	$('#logEdge').prop('disabled', !node);
}

// error is the most severe; a server logging at a level never emits anything less severe
function levelsFor(sources) {
	const top = LOG_LEVELS.indexOf(sources.logLevel);
	return top < 0 ? LOG_LEVELS : LOG_LEVELS.slice(0, top + 1);
}

function checkedLevels() {
	return logState.levels.filter(l => $('#logLevels input[value="' + l + '"]').prop('checked'));
}

function buildLevelBoxes(wanted) {
	const $group = $('#logLevels').empty();
	logState.levels.forEach(l => {
		const $box = $('<input type="checkbox">').attr('value', l).prop('checked', !wanted || wanted.includes(l));
		$('<label>').addClass('level-chip log-level-' + l).append($box).append(document.createTextNode(' ' + l)).appendTo($group);
	});
	const $shortcuts = $('<div>').addClass('level-shortcuts').prependTo($group);
	$('<a href="#">').addClass('level-shortcut').attr('data-levels', logState.levels.join(',')).text('All').appendTo($shortcuts);
	$('<a href="#">').addClass('level-shortcut').attr('data-levels', 'error,warn').text('Errors and warnings').appendTo($shortcuts);
	updateLevelSummary();
}

function updateLevelSummary() {
	const levels = checkedLevels();
	$('#logLevelSummary').text(
		levels.length === logState.levels.length ? 'All levels' :
		levels.length <= 3 ? levels.join(', ') :
		levels.length + ' of ' + logState.levels.length + ' levels');
}

function selectionQuery() {
	const params = new URLSearchParams();
	if (isServerSource()) {
		params.set('server', 'true');
	}
	else if (currentSource() !== ALL_SOURCE) {
		params.set('bot', currentSource());
		if ($('#logNode').val()) params.set('node', $('#logNode').val());
		if ($('#logEdge').val()) params.set('edge', $('#logEdge').val());
	}
	const levels = checkedLevels();
	if (levels.length < logState.levels.length) params.set('levels', levels.join(','));
	return params;
}

function rememberSelection() {
	const params = selectionQuery();
	params.delete('server');
	if (isServerSource()) params.set('source', 'server');
	history.replaceState(null, '', '?' + params.toString());
}

function pad(n, width) {
	return String(n).padStart(width, '0');
}

function formatTime(ms) {
	const d = new Date(ms);
	return pad(d.getHours(), 2) + ':' + pad(d.getMinutes(), 2) + ':' + pad(d.getSeconds(), 2) + '.' + pad(d.getMilliseconds(), 3);
}

function appendLines(entries) {
	const pane = document.getElementById('logPane');
	const frag = document.createDocumentFragment();
	entries.forEach(e => {
		const line = document.createElement('div');
		line.className = 'log-line log-level-' + e.level;
		const time = document.createElement('span');
		time.className = 'log-time';
		time.textContent = formatTime(e.time) + ' ';
		const ctx = document.createElement('span');
		ctx.className = 'log-context';
		ctx.textContent = '[' + e.context + '] ';
		const level = e.level === 'info' ? '' : '[' + e.level + '] ';
		line.append(time, ctx, document.createTextNode(level + e.message));
		frag.appendChild(line);
	});
	pane.appendChild(frag);
	logState.displayed += entries.length;
	while (logState.displayed > MAX_DISPLAYED_LINES && pane.firstChild) {
		pane.removeChild(pane.firstChild);
		--logState.displayed;
	}
	if ($('#logFollow').prop('checked')) {
		pane.scrollTop = pane.scrollHeight;
	}
}

function addNotice(text) {
	const pane = document.getElementById('logPane');
	const div = document.createElement('div');
	div.className = 'log-notice';
	div.textContent = text;
	pane.appendChild(div);
	++logState.displayed;
}

// one line per row, as shown, named after the selection
function saveDisplayed() {
	const text = Array.from(document.getElementById('logPane').children).map(row => row.textContent).join('\n');
	const parts = isServerSource() ? ['server'] : [currentSource() || 'all', $('#logNode').val(), $('#logEdge').val()];
	saveTextFile(text + '\n', ['robomerge'].concat(parts.filter(p => p), [saveFileTimestamp()]).join('-') + '.log');
}

function failureText(xhr) {
	// a login redirect comes back as a page, not JSON
	const text = xhr.status === 200 ? 'Your session may have expired. Reload the page.' : (xhr.responseText || xhr.statusText || '');
	return text.length > 300 ? text.slice(0, 300) + '...' : text;
}

function clearPane() {
	$('#logPane').empty();
	logState.displayed = 0;
	logState.cursor = undefined;
	logState.epoch = undefined;
}

function stopPolling() {
	if (logState.timer) {
		clearTimeout(logState.timer);
		logState.timer = null;
	}
}

function schedulePoll(delay) {
	stopPolling();
	const generation = logState.generation;
	logState.timer = setTimeout(() => fetchLogs(generation), delay);
}

function fetchLogs(generation) {
	const params = selectionQuery();
	const initial = logState.cursor === undefined;
	if (!initial) {
		params.set('since', logState.cursor);
		params.set('epoch', logState.epoch);
	}
	params.set('limit', PAGE_LINES);

	$.get('/api/logs?' + params.toString(), undefined, undefined, 'json')
		.done(result => {
			if (generation !== logState.generation) {
				return;
			}
			if (!result || !Array.isArray(result.entries)) {
				showLogMessage('Could not load logs: unexpected reply. Reload the page.', true);
				return;
			}
			showLogMessage('');
			if (result.reset) {
				clearPane();
				addNotice('The server restarted; showing its new log.');
				logState.generation++;
				fetchLogs(logState.generation);
				return;
			}
			if (initial && result.more) {
				addNotice('Older lines were left out. Only the most recent ' + PAGE_LINES + ' are shown.');
			}
			if (result.gap) {
				addNotice('Some lines were dropped from the server buffer before they could be read.');
			}
			appendLines(result.entries);
			logState.cursor = result.nextSince;
			logState.epoch = result.epoch;
			// a full page means there is more waiting, so don't idle
			schedulePoll(!initial && result.more ? 0 : POLL_MS);
		})
		.fail(xhr => {
			if (generation !== logState.generation) {
				return;
			}
			showLogMessage('Could not load logs: ' + failureText(xhr), true);
			if (xhr.status === 200) {
				// expired session: retrying only fetches the login page again
				return;
			}
			if (xhr.status === 400 || xhr.status === 403) {
				// the bot, node or edge may be gone after a config reload: relist and carry on
				stopPolling();
				logState.timer = setTimeout(() => refreshSources(generation), POLL_MS * 3);
			}
			else {
				schedulePoll(POLL_MS * 3);
			}
		});
}

// background: the periodic check for new bots, nodes and edges. It leaves polling alone
// unless the list changed under the current selection, and ignores failures.
function refreshSources(generation, background) {
	if (background) {
		if (logState.backgroundRefreshing) {
			return;
		}
		logState.backgroundRefreshing = true;
	}
	$.ajax({ url: '/api/logs/sources', dataType: 'json', timeout: background ? SOURCES_REFRESH_MS / 2 : 0 })
		.always(() => { if (background) logState.backgroundRefreshing = false; })
		.done(sources => {
			if (generation !== logState.generation) {
				return;
			}
			if (!sources || !Array.isArray(sources.bots)) {
				if (!background) {
					showLogMessage('Could not load the list of logs: unexpected reply. Reload the page.', true);
				}
				return;
			}
			if (background && JSON.stringify(sources) === JSON.stringify(logState.sources)) {
				return;
			}
			const selected = { source: $('#logSource').val(), node: $('#logNode').val(), edge: $('#logEdge').val() };
			logState.sources = sources;
			const levels = levelsFor(sources);
			const levelsChanged = levels.join() !== logState.levels.join();
			if (levelsChanged) {
				// somebody who had every level on keeps having every level on
				const wasAll = checkedLevels().length === logState.levels.length;
				const kept = checkedLevels().filter(l => levels.includes(l));
				logState.levels = levels;
				buildLevelBoxes(wasAll || !kept.length ? null : kept);
			}
			if (!hasAnySource(sources)) {
				stopPolling();
				// a poll already in flight must not write into the emptied view
				const next = ++logState.generation;
				showNoSources();
				logState.timer = setTimeout(() => refreshSources(next), SOURCES_RETRY_MS);
				return;
			}
			const wasEmpty = logState.noSources;
			logState.noSources = false;
			$('#logSource').prop('disabled', false);
			fillSelect($('#logSource'), sourceOptionsFor(sources), selected.source);
			refreshNodeOptions(selected.node);
			refreshEdgeOptions(selected.edge);
			const unchanged = !wasEmpty && !levelsChanged && selected.source === $('#logSource').val()
				&& selected.node === $('#logNode').val() && selected.edge === $('#logEdge').val();
			if (unchanged) {
				if (!background) {
					// nothing to correct, so keep the lines and the error, and try again later
					schedulePoll(POLL_MS * 3);
				}
				return;
			}
			showLogMessage('');
			restartLoading();
		})
		.fail(xhr => {
			if (!background && generation === logState.generation) {
				if (xhr.status === 200) {
					// expired session: retrying only fetches the login page again
					showLogMessage('Could not load the list of logs: ' + failureText(xhr), true);
				}
				else if (logState.noSources) {
					logState.timer = setTimeout(() => refreshSources(generation), SOURCES_RETRY_MS);
				}
				else {
					schedulePoll(POLL_MS * 3);
				}
			}
		});
}

function restartLoading() {
	stopPolling();
	logState.generation++;
	clearPane();
	rememberSelection();
	fetchLogs(logState.generation);
}

function hasAnySource(sources) {
	return sources.bots.length > 0 || !!sources.server;
}

function showNoSources() {
	logState.noSources = true;
	showLogMessage('There are no bots you can view logs for.', false);
	clearPane();
	$('#logControls select').prop('disabled', true);
}

function sourceOptionsFor(sources) {
	const sourceOptions = [{ value: ALL_SOURCE, label: 'All bots' }]
		.concat(sources.bots.map(b => ({ value: b.name, label: b.name })));
	if (sources.server) {
		sourceOptions.push({ value: SERVER_SOURCE, label: 'System Messages' });
	}
	return sourceOptions;
}

function initViewer(sources) {
	logState.sources = sources;
	const params = new URLSearchParams(window.location.search);

	if (!hasAnySource(sources)) {
		showNoSources();
		setTimeout(loadSources, SOURCES_RETRY_MS);
		return;
	}

	logState.noSources = false;
	$('#logSource').prop('disabled', false);
	const sourceOptions = sourceOptionsFor(sources);
	const wanted = params.get('source') === 'server' ? SERVER_SOURCE : (params.get('bot') || ALL_SOURCE);
	fillSelect($('#logSource'), sourceOptions, wanted);
	logState.levels = levelsFor(sources);
	const wantedLevels = (params.get('levels') || '').split(',').filter(l => logState.levels.includes(l));
	buildLevelBoxes(wantedLevels.length ? wantedLevels : null);
	refreshNodeOptions(params.get('node') || '');
	refreshEdgeOptions(params.get('edge') || '');

	$('#logSource').on('change', () => { refreshNodeOptions(''); refreshEdgeOptions(''); restartLoading(); });
	$('#logNode').on('change', () => { refreshEdgeOptions(''); restartLoading(); });
	$('#logEdge').on('change', restartLoading);
	$('#logLevels').on('change', 'input', function () {
		// at least one level stays on, otherwise there is nothing to show
		if (checkedLevels().length === 0) {
			$(this).prop('checked', true);
			return;
		}
		updateLevelSummary();
		restartLoading();
	});
	$('#logLevels').on('click', '.level-shortcut', function (e) {
		e.preventDefault();
		const wanted = $(this).attr('data-levels').split(',');
		$('#logLevels input').each(function () { $(this).prop('checked', wanted.includes($(this).val())); });
		updateLevelSummary();
		restartLoading();
	});
	$(document).on('click', e => {
		if (!$(e.target).closest('#logLevelMenu').length) $('#logLevelMenu').removeAttr('open');
	});
	$(document).on('keydown', e => {
		if (e.key === 'Escape') $('#logLevelMenu').removeAttr('open');
	});
	$('#logFollow').on('change', () => {
		if ($('#logFollow').prop('checked')) {
			const pane = document.getElementById('logPane');
			pane.scrollTop = pane.scrollHeight;
		}
	});

	restartLoading();
	setInterval(() => refreshSources(logState.generation, true), SOURCES_REFRESH_MS);
}

function loadSources() {
	$.get('/api/logs/sources', undefined, undefined, 'json')
		.done(sources => {
				if (!sources || !Array.isArray(sources.bots)) {
					showLogMessage('Could not load the list of logs: unexpected reply. Reload the page.', true);
					return;
				}
			showLogMessage('');
			initViewer(sources);
		})
		.fail(xhr => {
			showLogMessage('Could not load the list of logs: ' + failureText(xhr), true);
			if (xhr.status !== 200) {
				setTimeout(loadSources, POLL_MS * 3);
			}
		});
}

$(function () {
	$('#logSave').on('click', saveDisplayed);
	loadSources();
});
