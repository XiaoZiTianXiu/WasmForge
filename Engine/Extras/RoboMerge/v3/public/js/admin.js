// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// Admin tweakables panel. Renders the live-tweakable settings and the recent
// stomp backout-restore decision log, and applies changes via the admin API.
//
// All dynamic values are written with jQuery .text() / value setters and never
// interpolated into HTML, so a value coming back from the server cannot inject
// markup.

function showAdminMessage(text, isError) {
	const $msg = $('#adminMessage').empty();
	$('<div>')
		.addClass(isError ? 'alert alert-danger' : 'alert alert-success')
		.attr('role', 'alert')
		.text(text)
		.appendTo($msg);
}

// Build the per-row editor control for a tweakable, seeded with its current
// effective value. Returns a function that reads the control's current value.
function buildEditor(t) {
	let $input;
	let $control;
	let readValue;

	if (t.type === 'bool') {
		// Slider switch matching the dark-mode toggle (track + sliding thumb +
		// On/Off label). role="switch" keeps it keyboard-accessible; the on/off
		// state is driven by aria-checked rather than the global theme class.
		const checked = !!t.effectiveValue;
		const $btn = $('<button type="button" class="tweak-switch" role="switch">')
			.attr('aria-checked', checked ? 'true' : 'false')
			.attr('aria-label', t.label);
		$btn.append(
			$('<span class="tweak-switch-track" aria-hidden="true">')
				.append($('<span class="tweak-switch-thumb">')),
			// Label mirrors the Deployed column, which renders booleans as true/false.
			$('<span class="tweak-switch-label">').text(checked ? 'true' : 'false')
		);
		$btn.on('click', () => {
			const now = $btn.attr('aria-checked') !== 'true';
			$btn.attr('aria-checked', now ? 'true' : 'false');
			$('.tweak-switch-label', $btn).text(now ? 'true' : 'false');
		});
		$input = $btn;
		$control = $btn;
		readValue = () => $btn.attr('aria-checked') === 'true' ? 'true' : 'false';
	}
	else if (t.type === 'enum') {
		$input = $('<select class="form-control form-control-sm">');
		(t.enumValues || []).forEach(v => {
			$('<option>').attr('value', v).text(v).appendTo($input);
		});
		$input.val(t.effectiveValue);
		$control = $input;
		readValue = () => $input.val();
	}
	else if (t.type === 'string') {
		$input = $('<input type="text" class="form-control form-control-sm">')
			.val(t.effectiveValue);
		$control = $input;
		readValue = () => $input.val();
	}
	else { // int
		$input = $('<input type="number" class="form-control form-control-sm">')
			.val(t.effectiveValue);
		if (t.min !== undefined && t.min !== null) $input.attr('min', t.min);
		if (t.max !== undefined && t.max !== null) $input.attr('max', t.max);
		$control = $input;
		readValue = () => $input.val();
	}

	return { $input, $control, readValue };
}

function renderTweakable(t) {
	const $row = $('<tr>');

	const $setting = $('<td>');
	$('<strong>').text(t.label).appendTo($setting);
	$('<div>').addClass('text-muted').css('font-size', '0.85em').text(t.description).appendTo($setting);
	$setting.appendTo($row);

	const editor = buildEditor(t);
	const $valueCell = $('<td>');
	editor.$control.appendTo($valueCell);
	if (t.overridden) {
		$('<span>')
			.addClass('badge badge-warning')
			.css('margin-left', '0.5em')
			.text('overridden')
			.appendTo($valueCell);
	}
	$valueCell.appendTo($row);

	$('<td>').text(String(t.bootValue)).appendTo($row);

	// envVar is empty for runtime-only levers (e.g. log verbosity).
	$('<td>').append($('<code>').text(t.envVar || '(runtime only)')).appendTo($row);

	const $applyCell = $('<td>');
	$('<button>')
		.addClass('btn btn-sm btn-primary')
		.text('Apply')
		.click(() => applyTweakable(t.key, editor.readValue()))
		.appendTo($applyCell);
	$applyCell.appendTo($row);

	return $row;
}

function renderTweakables(list) {
	const $body = $('#tweakablesBody').empty();
	(list || []).forEach(t => $body.append(renderTweakable(t)));
}

function loadTweakables() {
	$.get('/api/admin/tweakables')
		.done(data => renderTweakables(data))
		.fail(xhr => showAdminMessage('Failed to load tweakables: ' + (xhr.responseText || xhr.statusText), true));
}

function applyTweakable(key, value) {
	$.post('/api/admin/tweakables/' + encodeURIComponent(key) + '?value=' + encodeURIComponent(value))
		.done(data => {
			showAdminMessage('Applied "' + key + '". Remember: this resets on restart.', false);
			// The handler returns the fresh view; re-render from it.
			if (data && data.data) {
				renderTweakables(data.data);
			}
			else {
				loadTweakables();
			}
		})
		.fail(xhr => showAdminMessage('Could not apply "' + key + '": ' + (xhr.responseText || xhr.statusText), true));
}

function backoutClCell(cl, swarmURL) {
	const $td = $('<td>');
	if (!cl) {
		return $td;
	}
	$td.append($(makeClMenuButton(cl, swarmURL)));
	return $td;
}

function renderBackoutLog(list) {
	const $body = $('#backoutLogBody').empty();
	if (!list || list.length === 0) {
		$('<tr>').append($('<td colspan="7">').addClass('text-muted').text('No decisions recorded since startup.')).appendTo($body);
		return;
	}
	list.forEach(e => {
		const $row = $('<tr>');
		$('<td>').text(new Date(e.time).toLocaleString()).appendTo($row);
		$('<td>').text(e.target).appendTo($row);
		backoutClCell(e.sourceCl, e.swarmURL).appendTo($row);
		backoutClCell(e.newCl, e.swarmURL).appendTo($row);
		$('<td>').text(e.outcome).appendTo($row);
		$('<td>').text(e.fileCount).appendTo($row);
		$('<td>').text(e.detail || '').appendTo($row);
		$body.append($row);
	});
}

function loadBackoutLog() {
	$.get('/api/admin/backout-restore-log')
		.done(data => renderBackoutLog(data))
		.fail(xhr => showAdminMessage('Failed to load backout-restore log: ' + (xhr.responseText || xhr.statusText), true));
}

function renderCollisionLog(list) {
	const $body = $('#collisionLogBody').empty();
	if (!list || list.length === 0) {
		$('<tr>').append($('<td colspan="7">').addClass('text-muted').text('No collisions swallowed since startup.')).appendTo($body);
		return;
	}
	list.forEach(e => {
		const $row = $('<tr>');
		$('<td>').text(new Date(e.time).toLocaleString()).appendTo($row);
		$('<td>').text(e.edge).appendTo($row);
		backoutClCell(e.sourceCl, e.swarmURL).appendTo($row);
		backoutClCell(e.collidingCl, e.swarmURL).appendTo($row);
		$('<td>').text(e.fileCount).appendTo($row);
		$('<td>').text(e.outcome).appendTo($row);
		$('<td>').text(e.detail || '').appendTo($row);
		$body.append($row);
	});
}

function loadCollisionLog() {
	$.get('/api/admin/integration-collision-log')
		.done(data => renderCollisionLog(data))
		.fail(xhr => showAdminMessage('Failed to load integration-collision log: ' + (xhr.responseText || xhr.statusText), true));
}

$(function() {
	loadTweakables();
	loadBackoutLog();
	loadCollisionLog();
});
