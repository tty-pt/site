/**
 * @file chat-client.js
 * @brief Browser coordinator for local in-browser LLM inference via Auren Wllama.
 */

import { AurenBrowserEngine } from '/vendor/auren/index.js';

(function() {
  'use strict';

  const DEFAULT_MODEL = 'lfm2-350m';
  const SYSTEM_PROMPT = 'You are a concise, helpful assistant. Answer questions directly and accurately.';

  let engine = null;
  let isGenerating = false;
  let isLoadingModel = false;
  let conversationHistory = [{ role: 'system', content: SYSTEM_PROMPT }];

  function dispatchToWasm(actionId, dataStr) {
    try {
      const client = window.__stl_client || window.steleClient;
      if (client && typeof client.dispatchAction === 'function') {
        client.dispatchAction(0, actionId, dataStr);
        return true;
      }
    } catch {
      /* Fallback to direct DOM manipulation */
    }
    return false;
  }

  function formatMB(bytes) {
    return `${(bytes / (1024 * 1024)).toFixed(0)} MB`;
  }

  function scrollViewport() {
    const viewport = document.querySelector('.chat-viewport');
    if (viewport) viewport.scrollTop = viewport.scrollHeight;
  }

  function setBadge(state, text) {
    const badge = document.querySelector('.chat-badge');
    if (!badge) return;
    badge.className = state === 'on'
      ? 'chat-badge badge-gpu-on'
      : state === 'err'
        ? 'chat-badge badge-gpu-err'
        : 'chat-badge badge-gpu-wait';
    const textEl = badge.querySelector('.chat-badge-text');
    if (textEl) {
      textEl.textContent = text;
    } else {
      badge.textContent = text;
    }
  }

  function setControlsDisabled(disabled) {
    const submitBtn = document.querySelector('#chat-submit-btn');
    const modelSelect = document.querySelector('#chat-model-select');
    if (submitBtn) submitBtn.disabled = disabled;
    if (modelSelect) modelSelect.disabled = isLoadingModel || isGenerating;
  }

  function setProgressVisible(visible) {
    const box = document.querySelector('.chat-progress-box');
    if (box) box.classList.toggle('is-hidden', !visible);
  }

  function handleProgress(progress) {
    const pct = Math.max(0, Math.min(100, Math.round(progress.percent || 0)));
    dispatchToWasm(4, String(pct));

    requestAnimationFrame(() => {
      const fill = document.querySelector('.chat-progress-fill');
      const label = document.querySelector('.chat-progress-label');
      const pctEl = document.querySelector('.chat-progress-pct');
      if (fill) fill.style.width = `${pct}%`;
      if (pctEl) pctEl.textContent = `${pct}%`;
      if (!label) return;

      if (progress.status === 'cached' || pct >= 100) {
        label.textContent = 'Model cached locally';
        setProgressVisible(false);
      } else {
        setProgressVisible(true);
        if (progress.status === 'loading_model') {
          label.textContent = 'Loading weights into WebAssembly memory...';
        } else if (progress.status === 'downloading') {
          if (progress.loaded && progress.total) {
            label.textContent = `Downloading weights (${formatMB(progress.loaded)} / ${formatMB(progress.total)})`;
          } else {
            label.textContent = 'Downloading weights...';
          }
        } else if (progress.status === 'initializing_wasm') {
          label.textContent = 'Starting WebAssembly runtime...';
        }
      }
    });
  }

  function clearMessagesDom() {
    const viewport = document.querySelector('.chat-viewport');
    if (!viewport) return;
    viewport.innerHTML =
      '<div class="chat-empty-state">' +
      '<p class="chat-empty-title">Private in-browser inference</p>' +
      '<p class="chat-empty-sub">Weights download directly from Hugging Face and stay cached in your browser. Ask anything or pick a prompt below.</p>' +
      '</div>';
  }

  function appendMessage(role, label, text) {
    const viewport = document.querySelector('.chat-viewport');
    const emptyState = document.querySelector('.chat-empty-state');
    if (emptyState) emptyState.remove();

    const msgEl = document.createElement('div');
    msgEl.className = `chat-msg msg-${role}`;

    const headerEl = document.createElement('div');
    headerEl.className = 'chat-msg-header';
    headerEl.textContent = label;

    const bodyEl = document.createElement('div');
    bodyEl.className = 'chat-msg-body';
    bodyEl.textContent = text;

    msgEl.appendChild(headerEl);
    msgEl.appendChild(bodyEl);

    if (viewport) {
      viewport.appendChild(msgEl);
      viewport.scrollTop = viewport.scrollHeight;
    }
    return msgEl;
  }

  function initChat() {
    const container = document.querySelector('.chat-container');
    if (!container) return;

    async function loadModel(modelKey, isSwitch) {
      isLoadingModel = true;
      setControlsDisabled(true);
      dispatchToWasm(6, modelKey);
      setBadge('wait', 'Loading Model...');
      setProgressVisible(true);

      try {
        if (!engine) {
          engine = new AurenBrowserEngine({
            modelKey,
            workerPath: '/vendor/auren/auren-worker.js?v=3'
          });
          await engine.init(handleProgress);
        } else if (isSwitch) {
          await engine.switchModel(modelKey, handleProgress);
        }

        dispatchToWasm(4, '100');
        dispatchToWasm(5, '1');
        requestAnimationFrame(() => {
          setBadge('on', 'WebAssembly Active');
          setProgressVisible(false);
        });
      } catch (err) {
        console.warn('[chat-client] Engine initialization note:', err.message);
        dispatchToWasm(5, '0');
        requestAnimationFrame(() => {
          setBadge('err', 'Model Load Failed');
          setProgressVisible(true);
          const label = document.querySelector('.chat-progress-label');
          if (label) label.textContent = `Error: ${err.message}`;
        });
      } finally {
        isLoadingModel = false;
        setControlsDisabled(isGenerating);
      }
    }

    async function runPrompt(text) {
      if (isGenerating) return;
      isGenerating = true;
      setControlsDisabled(true);

      conversationHistory.push({ role: 'user', content: text });

      const wasmHandled = dispatchToWasm(1, text);
      let bodyEl = null;
      let cursor = null;

      if (!wasmHandled) {
        appendMessage('user', 'You', text);
        const assistantMsg = appendMessage('assistant', 'Assistant', '');
        bodyEl = assistantMsg.querySelector('.chat-msg-body');
        cursor = document.createElement('span');
        cursor.className = 'chat-cursor';
        bodyEl.appendChild(cursor);
      } else {
        requestAnimationFrame(scrollViewport);
      }

      let accumulated = '';

      try {
        if (!engine || !engine.isReady) {
          for (let i = 0; i < 60; i++) {
            if (engine && engine.isReady) break;
            await new Promise((r) => setTimeout(r, 100));
          }
        }

        if (engine && engine.isReady) {
          for await (const token of engine.chatStream({
            messages: conversationHistory,
            prompt: text,
            maxTokens: 256,
            temperature: 0.4
          })) {
            accumulated += token;
            if (wasmHandled) {
              dispatchToWasm(2, token);
              requestAnimationFrame(scrollViewport);
            } else if (bodyEl && cursor) {
              bodyEl.insertBefore(document.createTextNode(token), cursor);
              scrollViewport();
            }
          }
        } else {
          const statusText = 'Model is still loading. Please try again once ready.';
          accumulated = statusText;
          if (wasmHandled) {
            dispatchToWasm(2, statusText);
          } else if (bodyEl && cursor) {
            bodyEl.insertBefore(document.createTextNode(statusText), cursor);
          }
        }

        if (accumulated.trim()) {
          conversationHistory.push({ role: 'assistant', content: accumulated.trim() });
        }
        dispatchToWasm(3, '');
      } catch (err) {
        if (wasmHandled) {
          dispatchToWasm(2, ` [Error: ${err.message}]`);
          dispatchToWasm(3, '');
        } else if (bodyEl && cursor) {
          bodyEl.insertBefore(document.createTextNode(` [Error: ${err.message}]`), cursor);
        }
      } finally {
        if (cursor && cursor.parentNode) cursor.remove();
        isGenerating = false;
        setControlsDisabled(isLoadingModel);
        requestAnimationFrame(scrollViewport);
      }
    }

    function resetConversation() {
      if (isGenerating) return;
      conversationHistory = [{ role: 'system', content: SYSTEM_PROMPT }];
      if (engine) engine.resetSession();
      if (!dispatchToWasm(7, '')) {
        clearMessagesDom();
      }
    }

    /* Delegated listeners survive WASM VDOM re-renders */
    container.addEventListener('submit', async (e) => {
      const form = e.target.closest('#chat-form');
      if (!form) return;
      e.preventDefault();
      const input = form.querySelector('#chat-input');
      if (!input || !input.value.trim() || isGenerating) return;
      const promptText = input.value.trim();
      input.value = '';
      await runPrompt(promptText);
    });

    container.addEventListener('click', async (e) => {
      const chip = e.target.closest('.btn-chip');
      if (chip) {
        const prompt = chip.getAttribute('data-prompt');
        if (prompt && !isGenerating) {
          await runPrompt(prompt);
        }
        return;
      }

      const clearBtn = e.target.closest('#chat-clear-btn');
      if (clearBtn) {
        resetConversation();
      }
    });

    container.addEventListener('change', async (e) => {
      const select = e.target.closest('#chat-model-select');
      if (!select || isLoadingModel || isGenerating) return;
      conversationHistory = [{ role: 'system', content: SYSTEM_PROMPT }];
      if (!dispatchToWasm(7, '')) clearMessagesDom();
      await loadModel(select.value, true);
    });

    /* Start initial model load */
    const initialSelect = container.querySelector('#chat-model-select');
    const initialModel = initialSelect ? initialSelect.value : DEFAULT_MODEL;
    loadModel(initialModel, false);
  }

  if (document.readyState === 'loading') {
    document.addEventListener('DOMContentLoaded', initChat);
  } else {
    initChat();
  }
})();
