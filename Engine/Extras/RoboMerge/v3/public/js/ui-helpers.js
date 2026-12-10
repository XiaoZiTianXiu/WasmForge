// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// ui-helpers.js -- Shared UI utility functions (modals, alerts) used across multiple pages.
//                  Must be loaded before boilerplate.js and any page-specific scripts.

// Displays a Bootstrap modal prompting the user for one or more text values.
// map:       { <key>: <promptText> | { prompt: <string>, default: <string>, optional: <bool> } }
// helpText:  optional HTML shown below the input(s)
// modalSize: optional Bootstrap modal size class e.g. 'modal-lg'
// okLabel:   optional label for the confirm button (default 'OK')
// title:     optional modal title. Required-ish for multi-field prompts; for a single
//            field it defaults to that field's prompt (preserving the original look).
// Returns a Promise resolving to { <key>: <value>, ... } on confirm, or null on cancel.
function promptForAsync(map, helpText, modalSize = '', okLabel = 'OK', title) {
	return new Promise((resolve, reject) => {
		const keys = Object.keys(map);
		if (keys.length === 0) {
			reject(new Error('promptForAsync requires at least one field'));
			return;
		}

		const spec = key => (typeof map[key] === 'object') ? map[key] : { prompt: map[key] };
		// Single field with no explicit title keeps the original look: title is the
		// field's prompt and the input renders bare (no label).
		const bareSingle = keys.length === 1 && !title;
		const modalTitle = title || (spec(keys[0]).prompt || keys[0]);

		const modalId = 'promptModal' + Date.now();
		const fieldHtml = keys.map((key, i) => {
			const p = spec(key);
			const def = p.default || '';
			const label = p.prompt || key;
			const inputId = `${modalId}_input_${i}`;
			if (bareSingle) {
				return `<input type="text" class="form-control" id="${inputId}" value="${htmlAttrEscape(def)}">`;
			}
			return `<div class="form-group">
				<label for="${inputId}">${htmlAttrEscape(label)}${p.optional ? ' <span class="text-muted">(optional)</span>' : ''}</label>
				<input type="text" class="form-control" id="${inputId}" value="${htmlAttrEscape(def)}">
			</div>`;
		}).join('');

		const modalHtml = `
			<div class="modal fade" id="${modalId}" tabindex="-1" role="dialog" data-backdrop="static" data-keyboard="false">
				<div class="modal-dialog ${modalSize}" role="document">
					<div class="modal-content">
						<div class="modal-header">
							<h5 class="modal-title">${htmlAttrEscape(modalTitle)}</h5>
							<button type="button" class="close" data-dismiss="modal" aria-label="Close">
								<span aria-hidden="true">&times;</span>
							</button>
						</div>
						<div class="modal-body">
							${fieldHtml}
							${helpText ? `<small class="form-text text-muted" style="white-space: pre-line; margin-top: 10px; font-family: monospace;">${helpText}</small>` : ''}
						</div>
						<div class="modal-footer">
							<button type="button" class="btn btn-secondary" id="${modalId}_cancel">Cancel</button>
							<button type="button" class="btn btn-primary" id="${modalId}_ok">${okLabel}</button>
						</div>
					</div>
				</div>
			</div>
		`;

		$('body').append(modalHtml);
		const $modal = $('#' + modalId);
		const $firstInput = $('#' + modalId + '_input_0');

		$modal.modal('show');

		$modal.on('shown.bs.modal', function() {
			$firstInput.focus().select();
		});

		$('#' + modalId + '_ok').on('click', function() {
			const result = {};
			keys.forEach((key, i) => {
				result[key] = $('#' + modalId + '_input_' + i).val();
			});
			$modal.modal('hide');
			resolve(result);
		});

		$('#' + modalId + '_cancel').on('click', function() {
			$modal.modal('hide');
			resolve(null);
		});

		$modal.find('input').on('keypress', function(e) {
			if (e.which === 13) {
				e.preventDefault();
				$('#' + modalId + '_ok').click();
			}
		});

		$modal.on('keydown', function(e) {
			if (e.which === 27) {
				$('#' + modalId + '_cancel').click();
			}
		});

		$modal.on('hidden.bs.modal', function() {
			$modal.remove();
		});
	});
}

// Input-less confirmation modal, styled like promptForAsync (replaces window.confirm).
// message: text shown in the body
// opts:    { title, okLabel, okClass } -- okClass e.g. 'btn-danger' for destructive actions
// Returns a Promise resolving to true (confirmed) or false (cancelled).
function confirmAsync(message, opts = {}) {
	return new Promise(resolve => {
		const title = opts.title || '';
		const okLabel = opts.okLabel || 'OK';
		const okClass = opts.okClass || 'btn-primary';
		const modalId = 'confirmModal' + Date.now();
		// Only render a header when a title is supplied; otherwise the message stands alone.
		const headerHtml = title ? `
						<div class="modal-header">
							<h5 class="modal-title">${htmlAttrEscape(title)}</h5>
							<button type="button" class="close" data-dismiss="modal" aria-label="Close">
								<span aria-hidden="true">&times;</span>
							</button>
						</div>` : '';
		const modalHtml = `
			<div class="modal fade" id="${modalId}" tabindex="-1" role="dialog" data-backdrop="static" data-keyboard="false">
				<div class="modal-dialog" role="document">
					<div class="modal-content">${headerHtml}
						<div class="modal-body">${htmlAttrEscape(message)}</div>
						<div class="modal-footer">
							<button type="button" class="btn btn-secondary" id="${modalId}_cancel">Cancel</button>
							<button type="button" class="btn ${okClass}" id="${modalId}_ok">${okLabel}</button>
						</div>
					</div>
				</div>
			</div>
		`;

		$('body').append(modalHtml);
		const $modal = $('#' + modalId);
		$modal.modal('show');

		$modal.on('shown.bs.modal', function() {
			$('#' + modalId + '_ok').focus();
		});
		$('#' + modalId + '_ok').on('click', function() {
			$modal.modal('hide');
			resolve(true);
		});
		$('#' + modalId + '_cancel').on('click', function() {
			$modal.modal('hide');
			resolve(false);
		});
		$modal.on('keydown', function(e) {
			if (e.which === 27) { $('#' + modalId + '_cancel').click(); }
		});
		$modal.on('hidden.bs.modal', function() {
			$modal.remove();
		});
	});
}

// Opens a Bootstrap modal prompting the user to reconsider a CL.
// promptText: title shown in the modal header
// defaultCL:  pre-populated value for the CL input (pass '' for blank)
// okLabel:    optional label for the confirm button (default 'Reconsider')
// Returns a Promise resolving to the entered CL string, or null on cancel.
const RECONSIDER_HELP_TEXT =
	'<div style="display:flex">Usage:&nbsp;<span>&lt;cl&gt; [#stomp] [#robomerge &lt;stream&gt; | #robomerge[&lt;bot&gt;] &lt;stream&gt; | ...]<span></div><br>'
	+ 'Examples:<br>'
	+ '<div style="padding-left:2ch">12345678</div>'
	+ '<div style="padding-left:2ch">12345678 #robomerge targetStream</div>'
	+ '<div style="display:flex">&nbsp;&nbsp;12345678&nbsp;<span>#robomerge[botName] targetStream | #robomerge[additionalBotName] additionalTargetStream</span></div>'
	+ '<br>'
	+ 'Flags:<br>'
	+ '<div style="display:flex">&nbsp;&nbsp;#stomp&nbsp;&mdash;&nbsp;<span>If a merge conflict occurs, stomp binary file conflicts instead of creating a shelf for manual resolution. Stomp applies only to the initial merge and is not propagated to subsequent merges in the flow.</span></div>'

function showReconsiderDialog(promptText, defaultCL, okLabel = 'Reconsider') {
	return promptForAsync({cl: {prompt: promptText, default: defaultCL}}, RECONSIDER_HELP_TEXT, 'modal-lg', okLabel)
}

// Adds a Bootstrap alert message to #status_message.
// closable: if true (default), adds a dismiss button and auto-fades after 10s.
//
// `content` may be a string (rendered as text) or a jQuery/DOM node (appended
// as-is). All wrappers below build a node tree so user-controlled text is
// always inserted via .text()/createTextNode and never parsed as HTML.
function displayMessage(content, alertStyle, closable = true) {
	window.scrollTo(0, 0);

	let messageDiv = $(`<div class="alert ${alertStyle} fade in show" role="alert">`)

	if (closable) {
		messageDiv.addClass("alert-dismissible")
		let button = $('<button type="button" class="close" data-dismiss="alert" aria-label="Close">')
		button.html('&times;')
		messageDiv.append(button)
		setTimeout(function() {
			messageDiv.slideUp().alert('close')
		}, 10000)
	}

	if (typeof content === 'string') {
		messageDiv.append(document.createTextNode(content))
	} else {
		messageDiv.append(content)
	}
	$('#status_message').append(messageDiv)
}

// Build "<strong>Label</strong> message" with the message inserted as text.
function _buildLabeledContent(label, message) {
	return $('<span>')
		.append($('<strong>').text(label))
		.append(document.createTextNode(' ' + message))
}

function displaySuccessfulMessage(message, closable = true) {
	displayMessage(_buildLabeledContent('Success!', message), "alert-success", closable)
}
function displayInfoMessage(message, closable = true) {
	displayMessage(message, "alert-info", closable)
}
function displayWarningMessage(message, closable = true) {
	displayMessage(_buildLabeledContent('Warning:', message), "alert-warning", closable)
}
function displayErrorMessage(message, closable = true) {
	displayMessage(_buildLabeledContent('Error:', message), "alert-danger", closable)
}

// Allowlist URL schemes for href values built from server/user-derived data.
// jQuery's .attr('href', url) does not sanitize the value — a `javascript:` or
// `data:` URL there executes on click. Returns the URL if its scheme is
// http/https/mailto, otherwise '#' (inert).
function safeHref(url) {
	if (typeof url !== 'string' || !url) return '#'
	try {
		const u = new URL(url, window.location.href)
		if (u.protocol === 'http:' || u.protocol === 'https:' || u.protocol === 'mailto:') {
			return url
		}
	} catch (_) {
		// fall through
	}
	return '#'
}

// HTML-attribute / text escaper. Used when composing HTML via string
// concatenation (e.g. botselect.js, trackchange.js) to keep server-derived
// names from breaking out of attributes. Prefer DOM construction + .text()
// where the surrounding code allows; this helper exists for the few places
// that still pump strings into innerHTML.
function htmlAttrEscape(s) {
	return String(s).replace(/[&<>"']/g, c => ({
		'&': '&amp;',
		'<': '&lt;',
		'>': '&gt;',
		'"': '&quot;',
		"'": '&#39;'
	})[c])
}
