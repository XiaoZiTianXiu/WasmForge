// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
"use strict"

// displayMessage, displaySuccessfulMessage, displayErrorMessage, promptForAsync
// and showReconsiderDialog are provided by ui-helpers.js, loaded before this script.

// Uses `htmlAttrEscape` from ui-helpers.js to safely embed server-derived
// strings (bot/node/edge names, stream labels) into data-* attributes when
// the surrounding code composes HTML via string concatenation. Prefer this
// over inline onclick="..." string interpolation, which was vulnerable to
// attribute breakout and would also be blocked by a strict CSP.

// Delegated handler: any .reconsider-link inserted by formatReconsiderButton
// dispatches through this single click handler, regardless of when the HTML
// was rendered into the DOM.
$(function() {
	$(document).on('click', '.reconsider-link', function(e) {
		e.preventDefault()
		const $a = $(this)
		const cl = Number($a.attr('data-cl'))
		doReconsider(
			$a.attr('data-bot'),
			$a.attr('data-node'),
			cl,
			$a.attr('data-edge'),
			$a.attr('data-label')
		)
	})
})

function doReconsider(bot, node, cl, edgeName, targetLabel) {
	const title = targetLabel ? `Reconsider CL#${cl} \u2192 ${targetLabel}` : `Reconsider CL#${cl}`
	showReconsiderDialog(title, String(cl))
		.then(data => {
			if (!data) return
			const base = `/api/op/bot/${encodeURIComponent(bot)}/node/${encodeURIComponent(node)}`
			const opPath = edgeName
				? `${base}/edge/${encodeURIComponent(edgeName)}/op/reconsider`
				: `${base}/op/reconsider`
			$.post(`${opPath}?${new URLSearchParams({cl: data.cl}).toString()}`)
				.then(() => displaySuccessfulMessage(`Reconsider of CL#${cl} queued successfully`))
				.catch(err => displayErrorMessage(`Error reconsidering CL#${cl}: ${err.responseText || err.message}`))
		})
}

function formatReconsiderButton(cl, reconsiderInfo) {
	if (!reconsiderInfo || reconsiderInfo.length === 0) {
		return '<td></td>'
	}
	let html = '<td><div class="btn-group">'
	html += `<button type="button" class="btn btn-sm btn-outline-secondary dropdown-toggle" data-toggle="dropdown">Reconsider</button>`
	html += `<div class="dropdown-menu">`
	for (let i = 0; i < reconsiderInfo.length; i++) {
		const entry = reconsiderInfo[i]
		if (i > 0) {
			html += `<div class="dropdown-divider"></div>`
		}
		html += `<h6 class="dropdown-header">${htmlAttrEscape(entry.bot)}</h6>`
		for (const target of entry.targets) {
			const edgeLower = target.edgeName.toLowerCase()
			const label = edgeLower === 'main' || edgeLower.endsWith('-main')
				? getStreamGraphName(target.stream)
				: target.edgeName
			// Server-derived names are escaped into data-* attributes; a
			// delegated click handler at the top of this file routes through
			// doReconsider(). No inline onclick interpolation.
			html += `<a class="dropdown-item reconsider-link" href="#"`
				+ ` data-bot="${htmlAttrEscape(entry.bot)}"`
				+ ` data-node="${htmlAttrEscape(entry.node)}"`
				+ ` data-cl="${htmlAttrEscape(cl)}"`
				+ ` data-edge="${htmlAttrEscape(target.edgeName)}"`
				+ ` data-label="${htmlAttrEscape(label)}">`
				+ `${htmlAttrEscape(label)}</a>`
		}
	}
	html += `</div></div></td>`
	return html
}

function getMergeMethodStyle(mergeMethod) {
	switch(mergeMethod) {
		case "automerge":
			return {color: "black", style: "solid"}
		case "initialSubmit":
			console.log("Unexpected mergeMethod of initialSubmit")
			return {color: "pink", style: "solid"}
		case "merge_with_conflict":
			return {color: "red", style: "dashed"}
		case "manual_merge":
			return {color: "darkgray", style: "dashed"}
		case "populate":
			return {color: "blue", style: "dashed"}
		case "transfer":
			return {color: "orange", style: "solid"}
	}
	console.log("UNKNOWN CASE: " + mergeMethod)
	return {color: "pink", style: "solid"}
}

function getStreamGraphName(streamDisplayName) {
	if (streamDisplayName.endsWith("/Main")) {
		return streamDisplayName
	}
	const match = streamDisplayName.match(/\/\/[^\/]+\/([^\/]+).*/)
	return match ? match[1] : streamDisplayName
}

async function generateChangeList(dataObj) {

	const swarmURL = dataObj.swarmURL || ''
	let html = '<div style="margin: auto; width: 80%;"><table class="table"><tbody>'
	// By default the keys are going to be numerically ordered, but we want changes to appear after their parent
	// So go through and build them in a list order we prefer
	const orderedChanges = Object.keys(dataObj.changes).map(k => parseInt(k))
	const placedChanges = new Set()
	for (let i = 0; i < orderedChanges.length; i++) {
		const sourceCL = dataObj.changes[orderedChanges[i].toString()].sourceCL
		if (sourceCL && !placedChanges.has(sourceCL)) {
			let insertPoint = undefined
			for (let j = i+1; j < orderedChanges.length; j++) {
				if (orderedChanges[j] == sourceCL) {
					insertPoint = j
				}
				else if (insertPoint) {
					// Keep the children with lower CL# of a given stream in numerical order
					if (orderedChanges[j] < orderedChanges[i]) {
						insertPoint = j
					} else {
						break
					}
				}
			}
			if (insertPoint) {
				const removedKey = orderedChanges.splice(i, 1)[0]
				orderedChanges.splice(insertPoint, 0, removedKey)
				i--
				continue
			}
		}
		placedChanges.add(orderedChanges[i])
	}
	for (const cl of orderedChanges) {
		const clKey = cl.toString()
		const changeDetails = dataObj.changes[clKey]
		html += '<tr valign="middle">'
		html += `<td><b>${changeDetails.streamDisplayName}</b></td>`
		html += `<td style="overflow:visible">${makeClMenuButton(cl, swarmURL, {hideTrackChanges: true, allowBackout: true, backoutDisabledReason: changeDetails.backoutDisabledReason || '', serverId: changeDetails.serverId || ''})}</td>`
		html += formatReconsiderButton(cl, changeDetails.reconsiderInfo)
		html += '</tr>'
	}
	html += "</tbody></table></div>"

	return html
}

function createGraph(changes) {
	let lines = [
		'digraph robomerge {',
		'fontname="sans-serif"; labelloc=top; fontsize=16;',
		'edge [penwidth=2]; nodesep=.7; ranksep=1.2;',
		'node [shape=box, style=filled, fontname="sans-serif", fillcolor=moccasin];'
	]
	for (let change in changes) {
		const changeDetails = changes[change]
		let attrs = [
			['label', `<<b>${getStreamGraphName(changeDetails.streamDisplayName)}</b><br/>${change}>`],
			['tooltip', changeDetails.swarmLink ? `"${changeDetails.swarmLink}"` : `"CL# ${change}"`],
			['target', `"_blank"`],
			['margin', `"0.5,0.1"`],
			['fontsize', 15],
		]
		if (changeDetails.swarmLink) {
			attrs.push(['URL', `"${changeDetails.swarmLink}"`])
		}
		const attrStrs = attrs.map(([key, value]) => `${key}=${value}`)
		lines.push(`_${change} [${attrStrs.join(', ')}];`);	
	}
	// Track which mergeMethods this graph actually uses so we can prune the
	// legend down to only the relevant rows below.
	const usedMergeMethods = new Set();
	for (let change in changes) {
		if (changes[change].sourceCL in changes) {
			usedMergeMethods.add(changes[change].mergeMethod);
			if (changes[change].mergeMethod == "automerge") {
				lines.push(`_${changes[change].sourceCL} -> _${change};`)
			} else {
				const mergeMethodStyle = getMergeMethodStyle(changes[change].mergeMethod)
				lines.push(`_${changes[change].sourceCL} -> _${change} [color=${mergeMethodStyle.color}, style=${mergeMethodStyle.style}];`)
			}
		}
	}
	lines.push('}')

	// mergeMethod → legend row's .arrow CSS class. Keep in sync with the
	// trackchange.html legend (Auto merge / Merge w/ conflict / Manual merge
	// / Populate / Transfer).
	const LEGEND_CLASS_BY_MERGE_METHOD = {
		automerge:           'auto-merge-arrow',
		merge_with_conflict: 'red-arrow',
		manual_merge:        'on-request-arrow',
		populate:            'populate-arrow',
		transfer:            'gated-auto-merge-arrow'
	};
	const keepClasses = new Set();
	usedMergeMethods.forEach(m => {
		const cls = LEGEND_CLASS_BY_MERGE_METHOD[m];
		if (cls) keepClasses.add(cls);
	});

    // Column layout: scrollable graph on top, centered legend underneath.
    // The legend lives outside the scroll container so it stays steady when
    // the user pans the graph left/right.
    const graphContainer = $('<div>').css({display: 'flex', flexDirection: 'column', alignItems: 'center', width: '100%'});
    const scroller = $('<div>').css({
        width: '100%',
        overflowX: 'auto',
        textAlign: 'center'
    }).appendTo(graphContainer);
    const flowGraph = $('<div class="flow-graph">').css({display: 'inline-block', float: 'none', verticalAlign: 'top', minWidth: '400px'}).appendTo(scroller);
    flowGraph.append($('<div>').css('text-align', 'center').text("Building graph..."));
    renderGraph(lines.join('\n'))
        .then(svg => {
        const $legend = $('#graph-key-template')
            .clone()
            .removeAttr('id')
            .removeClass('initiallyHidden')     // template was hidden — show the clone
            .css({display: 'inline-block', marginTop: '20px'});
        // Show only rows whose arrow type appears in this changelist fanout.
        if (typeof pruneLegendByClasses === 'function') {
            pruneLegendByClasses($legend, keepClasses);
        }
        $legend.appendTo(graphContainer);
        const span = $('<div style="margin: auto; display: flex; justify-content: center;">').html(svg);
        const svgEl = $('svg', span).addClass('branch-graph');
        const naturalHeight = parseInt(svgEl.attr('height'));
        svgEl.removeAttr('width');
        const height = Math.max(Math.round(naturalHeight * 0.7), 60);
        svgEl.attr('height', height + 'px').css('vertical-align', 'top');
        flowGraph.empty();
        flowGraph.append(span);
        // Apply theme-aware node coloring (custom fills → outlines on dark).
        if (typeof applyThemeToNodeColors === 'function') applyThemeToNodeColors(svgEl[0]);
    });
    return graphContainer;
}

async function buildResults(data) {
	if (Object.keys(data.data.changes).length > 0) {
		const $successPanel = $('#success-panel');
		if (data.data.partialMessage) {
			$('#partial-banner', $successPanel)
				.text(data.data.partialMessage)
				.show();
		}
		$('#changes', $successPanel).html(await generateChangeList(data.data));
		$successPanel.show();
		$('#graph').append(createGraph(data.data.changes))
	} else {
		const $errorPanel = $('#error-panel');
		$('pre', $errorPanel).html('No results found.')
		if (data.data.swarmURL) {
			$('.swarmURL').html(`<a href="${data.data.swarmURL}/changes/${data.data.originalCL.cl}" target="_blank">CL# ${data.data.originalCL.cl}</a>`)
		}
		$errorPanel.show();
	}
	receivedTrackingResults()
}

function friendlyErrorMessage(error) {
	const status = error.status;
	const respText = error.responseText || '';
	// Upstream proxy (nginx, ALB) error pages are HTML. Don't dump the raw
	// HTML body into the error pane — translate to something the user can act on.
	const isHtmlResponse = /<html|<!doctype/i.test(respText);
	if (isHtmlResponse || status >= 500) {
		if (status === 504) {
			return 'Robomerge took too long tracing this CL. Try again, or narrow the trace with the bots / streams / depots filters described below.';
		}
		if (status === 502 || status === 503) {
			return `Upstream proxy returned ${status}. Robomerge may be restarting or unreachable — try again in a moment.`;
		}
		if (status >= 500) {
			return `Server returned ${status}. Try again, and report it if it keeps happening.`;
		}
	}
	if (respText) {
		return respText.replace(/\t/g, '    ');
	}
	return 'Internal error: ' + (error.message || 'unknown');
}

function doit(query) {
	$.get(query)
	.then(data => buildResults(data))
	.catch(error => {
		const $errorPanel = $('#error-panel');
		$('pre', $errorPanel).text(friendlyErrorMessage(error));
		$errorPanel.show();
		receivedTrackingResults()
	});
}

function receivedTrackingResults(message) {
	$('#loadingDiv').fadeOut("fast", "swing", function() { 
		$('#changes').fadeIn("fast") 
		$('#graph').fadeIn("fast")
	})
}

window.doTrackChange = doit;
