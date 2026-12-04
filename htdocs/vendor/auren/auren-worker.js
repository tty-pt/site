/**
 * @file auren-worker.js
 * @brief Dedicated Web Worker for 100% in-browser LLM neural inference using WebAssembly llama.cpp (Wllama)
 *        with full auren-chat conversation standards, persistent sessions, and GGUF models.
 */

import { Wllama } from "./wllama/wllama.js";

let wllama = null;
let currentModelId = "";
let isReady = false;
let initError = null;
let activeSession = null;

/**
 * Conversation session manager implementing axil-auren / auren-chat standards:
 * - Persistent session lifecycle keyed by sessionId
 * - Dynamic sliding-window context trimming (system prompt pinned, FIFO turn eviction)
 * - Model-native ChatML formatting and prefix KV persistence
 */
class AurenConversationSession {
  constructor(sessionId = "default-session", systemPrompt = "You are a concise, helpful assistant. Answer questions directly and accurately.") {
    this.sessionId = sessionId;
    this.systemPrompt = systemPrompt;
    this.messages = [{ role: "system", content: systemPrompt }];
    this.maxContextTokens = 2048;
  }

  addUserMessage(content) {
    this.messages.push({ role: "user", content });
  }

  addAssistantMessage(content) {
    this.messages.push({ role: "assistant", content });
  }

  reset() {
    this.messages = [{ role: "system", content: this.systemPrompt }];
  }

  /**
   * Sliding-window dialogue trimming matching qllm_chat() in libauren.c:
   * Retain root system prompt (messages[0]), evict oldest completed (user, assistant) pair.
   */
  getTrimmedMessages(wllamaInstance) {
    const msgs = [...this.messages];
    if (msgs.length <= 2) return msgs;

    while (msgs.length > 2) {
      let tokenCount = 0;
      if (wllamaInstance && typeof wllamaInstance.tokenize === "function") {
        try {
          const text = msgs.map((m) => `${m.role}: ${m.content}`).join("\n");
          tokenCount = wllamaInstance.tokenize(text).length;
        } catch {
          tokenCount = msgs.reduce((acc, m) => acc + Math.ceil(m.content.length / 3.5), 0);
        }
      } else {
        tokenCount = msgs.reduce((acc, m) => acc + Math.ceil(m.content.length / 3.5), 0);
      }

      if (tokenCount <= this.maxContextTokens) break;

      /* Pin root system prompt at index 0, drop oldest dialogue pair */
      msgs.splice(1, 2);
    }
    return msgs;
  }
}

activeSession = new AurenConversationSession();

const DEFAULT_MODEL_KEY = "lfm2-350m";

const MODEL_URLS = {
  "lfm2-350m": "https://huggingface.co/LiquidAI/LFM2-350M-GGUF/resolve/main/LFM2-350M-Q4_K_M.gguf",
  "lfm2-700m": "https://huggingface.co/LiquidAI/LFM2-700M-GGUF/resolve/main/LFM2-700M-Q4_K_M.gguf",
  "qwen": "https://huggingface.co/Qwen/Qwen2.5-0.5B-Instruct-GGUF/resolve/main/qwen2.5-0.5b-instruct-q4_k_m.gguf",
  "smollm2": "https://huggingface.co/bartowski/SmolLM2-360M-Instruct-GGUF/resolve/main/SmolLM2-360M-Instruct-Q4_K_M.gguf",
};

const VISION_MODELS = {
  "lfm2-vl-450m": {
    url: "https://huggingface.co/LiquidAI/LFM2-VL-450M-GGUF/resolve/main/LFM2-VL-450M-Q4_0.gguf",
    mmprojUrl: "https://huggingface.co/LiquidAI/LFM2-VL-450M-GGUF/resolve/main/mmproj-LFM2-VL-450M-Q8_0.gguf",
    n_ctx: 4096,
    image_max_tokens: 512,
  },
  "smolvlm-256m": {
    url: "https://huggingface.co/ggml-org/SmolVLM-256M-Instruct-GGUF/resolve/main/SmolVLM-256M-Instruct-Q8_0.gguf",
    mmprojUrl: "https://huggingface.co/ggml-org/SmolVLM-256M-Instruct-GGUF/resolve/main/mmproj-SmolVLM-256M-Instruct-Q8_0.gguf",
    n_ctx: 4096,
    image_max_tokens: 512,
  },
  "smolvlm-500m": {
    url: "https://huggingface.co/ggml-org/SmolVLM-500M-Instruct-GGUF/resolve/main/SmolVLM-500M-Instruct-Q8_0.gguf",
    mmprojUrl: "https://huggingface.co/ggml-org/SmolVLM-500M-Instruct-GGUF/resolve/main/mmproj-SmolVLM-500M-Instruct-Q8_0.gguf",
    n_ctx: 4096,
    image_max_tokens: 512,
  },
  "lfm2.5-vl-1.6b": {
    url: "https://huggingface.co/LiquidAI/LFM2.5-VL-1.6B-GGUF/resolve/main/LFM2.5-VL-1.6B-Q4_K_M.gguf",
    mmprojUrl: "https://huggingface.co/LiquidAI/LFM2.5-VL-1.6B-GGUF/resolve/main/mmproj-LFM2.5-VL-1.6b-Q8_0.gguf",
    n_ctx: 4096,
    image_max_tokens: 768,
  },
  "qwen3-vl-2b": {
    url: "https://huggingface.co/Qwen/Qwen3-VL-2B-Instruct-GGUF/resolve/main/Qwen3VL-2B-Instruct-Q4_K_M.gguf",
    mmprojUrl: "https://huggingface.co/Qwen/Qwen3-VL-2B-Instruct-GGUF/resolve/main/mmproj-Qwen3VL-2B-Instruct-Q8_0.gguf",
    n_ctx: 4096,
    image_max_tokens: 768,
  },
  "escriba-ocr-1b": {
    url: "https://huggingface.co/tardellirs/Escriba-OCR-1B-GGUF/resolve/main/Escriba-OCR-1B-Q4_K_M.gguf",
    mmprojUrl: "https://huggingface.co/tardellirs/Escriba-OCR-1B-GGUF/resolve/main/mmproj-Escriba-OCR-1B-Q8_0.gguf",
    n_ctx: 4096,
    image_max_tokens: 768,
    imageOnlyPrompt: true,
  },
};

function resolveModelSpec(modelKey, customUrl, customMmprojUrl) {
  if (customUrl && /^https?:\/\/.+\.gguf(\?.*)?$/i.test(customUrl)) {
    const spec = { url: customUrl, n_ctx: 2048 };
    if (customMmprojUrl && /^https?:\/\/.+\.gguf(\?.*)?$/i.test(customMmprojUrl)) {
      spec.mmprojUrl = customMmprojUrl;
      spec.n_ctx = 4096;
      spec.image_max_tokens = 512;
    }
    return spec;
  }
  if (modelKey && VISION_MODELS[modelKey]) {
    return VISION_MODELS[modelKey];
  }
  const url = MODEL_URLS[modelKey] || MODEL_URLS[DEFAULT_MODEL_KEY];
  return { url, n_ctx: 2048 };
}

/**
 * Initialize WebAssembly llama.cpp engine with GGUF (and optional mmproj vision projector)
 * entirely inside the browser.
 */
let debugMode = false;

function sameOriginModelUrl(remoteUrl) {
  try {
    const u = new URL(remoteUrl);
    if (u.hostname !== "huggingface.co") return null;
    const file = u.pathname.split("/").pop();
    if (!file || !/^[A-Za-z0-9._-]+\.gguf$/i.test(file)) return null;
    return new URL("./models/" + encodeURIComponent(file), import.meta.url).href;
  } catch {
    return null;
  }
}

async function prepareSameOriginFile(remoteUrl, onProgress, baseLoaded, combinedTotal) {
  const localUrl = sameOriginModelUrl(remoteUrl);
  if (!localUrl) return remoteUrl;

  for (let i = 0; i < 1500; i++) {
    let res;
    try {
      res = await fetch(localUrl + "?prepare=1", {
        credentials: "same-origin",
        cache: "no-store",
      });
    } catch {
      return remoteUrl;
    }
    if (!res.ok) {
      return remoteUrl;
    }
    let st;
    try {
      st = await res.json();
    } catch {
      return remoteUrl;
    }
    if (st && st.ready) {
      return localUrl;
    }
    if (st && st.state === "failed") {
      console.warn("[auren-worker] Server model cache failed:", st.error || "unknown");
      return remoteUrl;
    }
    const fileLoaded = Number((st && st.loaded) || 0);
    const fileTotal = Number((st && st.total) || 0);
    const loaded = baseLoaded + fileLoaded;
    const total = combinedTotal > 0 ? Math.max(combinedTotal, loaded) : (baseLoaded + fileTotal);
    const percent = total > 0 ? Math.min(99, Math.round((loaded / total) * 100)) : 5;
    onProgress({
      status: "downloading",
      percent,
      loaded,
      total,
    });
    await new Promise((r) => setTimeout(r, 400));
  }
  return remoteUrl;
}

async function prepareModelSource(spec, onProgress) {
  const urls = spec.mmprojUrl ? [spec.url, spec.mmprojUrl] : [spec.url];
  const resolved = [];
  let baseLoaded = 0;

  for (const u of urls) {
    const out = await prepareSameOriginFile(u, onProgress, baseLoaded, 0);
    resolved.push(out);
    if (out !== u) {
      try {
        const res = await fetch(out + "?status=1", {
          credentials: "same-origin",
          cache: "no-store",
        });
        if (res.ok) {
          const st = await res.json();
          if (st && st.size) baseLoaded += Number(st.size);
        }
      } catch {
        /* ignore status probe */
      }
    }
  }

  return spec.mmprojUrl
    ? { url: resolved[0], mmprojUrl: resolved[1] }
    : resolved[0];
}

async function loadWllamaModel(modelKey, customUrl, customMmprojUrl, onProgress, opts = {}) {
  const spec = resolveModelSpec(modelKey, customUrl, customMmprojUrl);
  const specId = spec.mmprojUrl ? `${spec.url}|${spec.mmprojUrl}` : spec.url;

  if (wllama && currentModelId === specId && isReady) {
    onProgress({ status: "cached", percent: 100 });
    return "wasm-llamacpp";
  }

  isReady = false;
  if (wllama) {
    try {
      await wllama.exit();
    } catch {
      /* ignore teardown errors */
    }
    wllama = null;
    currentModelId = "";
  }
  if (activeSession) {
    activeSession.reset();
  }

  try {
    debugMode = !!opts.debug;
    const wasmPath = new URL("./wllama/wllama.wasm", import.meta.url).href;
    const configPaths = {
      default: wasmPath,
      "single-thread/wllama.wasm": wasmPath,
      "multi-thread/wllama.wasm": wasmPath,
    };

    wllama = new Wllama(configPaths, {
      suppressNativeLog: !debugMode,
      parallelDownloads: spec.mmprojUrl ? 1 : 2,
      allowOffline: true,
    });

    onProgress({ status: "initializing_wasm", percent: 5 });

    const source = await prepareModelSource(spec, onProgress);

    const loadOpts = {
      useCache: true,
      n_ctx: spec.n_ctx || 2048,
      progressCallback: (prog) => {
        if (prog && prog.total > 0) {
          const percent = Math.min(99, Math.round((prog.loaded / prog.total) * 100));
          onProgress({
            status: prog.loaded >= prog.total ? "loading_model" : "downloading",
            percent,
            loaded: prog.loaded,
            total: prog.total,
          });
        }
      },
    };
    if (opts.nGpuLayers !== undefined) {
      loadOpts.n_gpu_layers = opts.nGpuLayers;
    }
    if (opts.nThreads !== undefined) {
      loadOpts.n_threads = opts.nThreads;
    }
    if (opts.flashAttn !== undefined) {
      loadOpts.flash_attn = opts.flashAttn;
    }
    if (spec.mmprojUrl) {
      loadOpts.n_parallel = 1;
    }
    if (debugMode) {
      loadOpts.log_level = 4;
    }
    if (spec.image_max_tokens) {
      loadOpts.image_max_tokens = spec.image_max_tokens;
    }

    /* Load GGUF (+ optional mmproj) via OPFS caching with transient network retry */
    const maxAttempts = 3;
    let lastErr = null;
    for (let attempt = 1; attempt <= maxAttempts; attempt++) {
      try {
        await wllama.loadModelFromUrl(source, loadOpts);
        lastErr = null;
        break;
      } catch (err) {
        lastErr = err;
        const msg = (err && err.message) ? err.message : String(err);
        const isTransient = /network|fetch|abort|timeout|reset|eof/i.test(msg);
        if (!isTransient || attempt >= maxAttempts) {
          throw err;
        }
        onProgress({ status: "retrying", percent: 0, attempt: attempt + 1, maxAttempts });
        await new Promise((r) => setTimeout(r, 1500 * attempt));
      }
    }
    if (lastErr) {
      throw lastErr;
    }

    onProgress({ status: "cached", percent: 100 });
    currentModelId = specId;
    isReady = true;
    initError = null;
    return "wasm-llamacpp";
  } catch (err) {
    console.warn("[auren-worker] In-browser Wllama initialization error:", err);
    initError = err;
    return null;
  }
}

self.onmessage = async (e) => {
  const {
    type,
    modelKey,
    modelUrl,
    mmprojUrl,
    debug,
    nGpuLayers,
    nThreads,
    streamId,
    messages,
    systemPrompt,
    prompt,
    images,
    maxTokens,
    temperature,
    repeatPenalty,
    responseFormat,
    imageOnlyPrompt,
    sessionId,
  } = e.data;

  if (type === "init") {
    self.postMessage({ type: "progress", data: { status: "downloading", percent: 0 } });

    const resolvedKey = (modelKey && (MODEL_URLS[modelKey] || VISION_MODELS[modelKey]))
      ? modelKey
      : DEFAULT_MODEL_KEY;
    const backend = await loadWllamaModel(resolvedKey, modelUrl || null, mmprojUrl || null, (prog) => {
      self.postMessage({ type: "progress", data: prog });
    }, { debug: !!debug, nGpuLayers, nThreads });

    if (backend) {
      let hasVision = false;
      try {
        hasVision = !!(wllama && wllama.supportInputModality("image"));
      } catch {
        hasVision = false;
      }
      self.postMessage({
        type: "ready",
        backend,
        modelKey: resolvedKey,
        modelId: currentModelId,
        hasVision,
      });
    } else {
      self.postMessage({
        type: "error",
        error: initError ? initError.message : "Failed to initialize WebAssembly llama.cpp engine",
      });
    }
  } else if (type === "reset") {
    if (activeSession) {
      activeSession.reset();
    }
    self.postMessage({ type: "reset_done" });
  } else if (type === "vision") {
    if (!isReady || !wllama) {
      self.postMessage({
        type: "error",
        streamId,
        error: initError ? initError.message : "In-browser WebAssembly vision model is not ready",
      });
      return;
    }

    try {
      const imgList = Array.isArray(images) ? images : [];
      if (imgList.length > 0 && !wllama.supportInputModality("image")) {
        throw new Error("Loaded model does not support image input (missing mmproj vision projector)");
      }

      const activeSpec = VISION_MODELS[currentModelId] || {};
      const omitDefaultText = !!imageOnlyPrompt || !!activeSpec.imageOnlyPrompt;

      const vMessages = [];
      if (systemPrompt) {
        vMessages.push({ role: "system", content: systemPrompt });
      }
      if (imgList.length > 0) {
        const contentParts = [];
        for (const img of imgList) {
          if (img instanceof Uint8Array) {
            contentParts.push({ type: "image", data: img });
          } else if (img instanceof ArrayBuffer) {
            contentParts.push({ type: "image", data: new Uint8Array(img) });
          } else if (ArrayBuffer.isView(img)) {
            contentParts.push({
              type: "image",
              data: new Uint8Array(img.buffer, img.byteOffset, img.byteLength),
            });
          }
        }
        if (prompt) {
          contentParts.push({ type: "text", text: prompt });
        } else if (!omitDefaultText) {
          contentParts.push({ type: "text", text: "Transcribe this document." });
        }
        vMessages.push({ role: "user", content: contentParts });
      } else {
        vMessages.push({ role: "user", content: prompt || "" });
      }

      const cmplOpts = {
        messages: vMessages,
        stream: true,
        max_tokens: maxTokens || 768,
        temperature: temperature !== undefined ? temperature : 0.1,
        top_p: 0.9,
        repeat_penalty: repeatPenalty !== undefined ? repeatPenalty : 1.15,
      };
      if (imgList.length > 0 && !responseFormat) {
        cmplOpts.dry_multiplier = 0.8;
        cmplOpts.frequency_penalty = 0.2;
      }
      if (responseFormat) {
        cmplOpts.response_format = responseFormat;
      }

      for await (const chunk of await wllama.createChatCompletion(cmplOpts)) {
        const piece = chunk.choices?.[0]?.delta?.content;
        if (piece) {
          self.postMessage({ type: "token", streamId, token: piece });
        }
      }

      self.postMessage({ type: "done", streamId });
    } catch (err) {
      console.warn("[auren-worker] In-browser vision inference exception:", err);
      self.postMessage({ type: "error", streamId, error: err.message });
    }
  } else if (type === "generate") {
    if (!isReady || !wllama) {
      self.postMessage({
        type: "error",
        streamId,
        error: initError ? initError.message : "In-browser WebAssembly llama.cpp engine is not ready",
      });
      return;
    }

    if (sessionId && activeSession.sessionId !== sessionId) {
      activeSession = new AurenConversationSession(sessionId);
    }

    /* Record user message */
    const userText = prompt || (messages && messages[messages.length - 1]?.content) || "";
    if (userText) {
      activeSession.addUserMessage(userText);
    }

    const trimmedConv = activeSession.getTrimmedMessages(wllama);
    let fullReply = "";

    try {
      /* Pure in-browser neural generation using llama.cpp WebAssembly */
      for await (const chunk of await wllama.createChatCompletion({
        messages: trimmedConv,
        stream: true,
        max_tokens: maxTokens || 256,
        temperature: temperature !== undefined ? temperature : 0.4,
        top_p: 0.9,
      })) {
        const piece = chunk.choices?.[0]?.delta?.content;
        if (piece) {
          fullReply += piece;
          self.postMessage({ type: "token", streamId, token: piece });
        }
      }

      if (fullReply) {
        activeSession.addAssistantMessage(fullReply);
      }
      self.postMessage({ type: "done", streamId });
    } catch (err) {
      console.warn("[auren-worker] In-browser generation exception:", err);
      self.postMessage({ type: "error", streamId, error: err.message });
    }
  }
};
