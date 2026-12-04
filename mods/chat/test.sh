#!/bin/sh
set -e

BASE="${BASE:-http://localhost:${PORT:-8080}}"

fail() { echo "FAIL: $1"; exit 1; }
pass() { echo "PASS: $1"; }

echo "=== Testing mods/chat ==="

# 1. Page GET /chat
echo -n "1. GET /chat... "
res=$(curl -s -i "$BASE/chat")
echo "$res" | grep -q "200 OK" || fail "expected 200 OK"
echo "$res" | grep -q "<title>Chat</title>" || fail "missing Chat title in HTML"
echo "$res" | grep -q "chat-title-row" || fail "missing chat-title-row in HTML"
echo "$res" | grep -q "chat-container" || fail "missing chat-container in HTML"
echo "$res" | grep -q "/chat-client.js" || fail "missing chat-client.js script tag"
echo "$res" | grep -q "lfm2-350m" || fail "missing lfm2-350m default option"
echo "$res" | grep -q "lfm2-700m" || fail "missing lfm2-700m option"
echo "$res" | grep -q "qwen" || fail "missing qwen option"
pass "Chat page renders correctly with SSR"

# 2. Redirect GET /chat/
echo -n "2. GET /chat/ redirect... "
code=$(curl -sw "%{http_code}" -o /dev/null "$BASE/chat/")
[ "$code" = "301" ] || fail "expected 301, got $code"
pass "301 redirect verified"

# 3. Static asset GET /chat.css
echo -n "3. GET /chat.css... "
code=$(curl -sw "%{http_code}" -o /dev/null "$BASE/chat.css")
[ "$code" = "200" ] || fail "expected 200 for chat.css, got $code"
pass "chat.css served"

# 4. Static asset GET /chat-client.js
echo -n "4. GET /chat-client.js... "
code=$(curl -sw "%{http_code}" -o /dev/null "$BASE/chat-client.js")
[ "$code" = "200" ] || fail "expected 200 for chat-client.js, got $code"
pass "chat-client.js served"

# 5. WebAssembly engine GET /vendor/auren/wllama/wllama.wasm
echo -n "5. GET /vendor/auren/wllama/wllama.wasm... "
code=$(curl -s -I "$BASE/vendor/auren/wllama/wllama.wasm" | grep -i "HTTP/" | awk '{print $2}')
[ "$code" = "200" ] || fail "expected 200 for wllama.wasm, got $code"
pass "wllama.wasm served"

# 6. Worker references direct Hugging Face URLs, not local /models/
echo -n "6. Worker uses remote Hugging Face GGUF URLs... "
worker=$(curl -s "$BASE/vendor/auren/auren-worker.js")
echo "$worker" | grep -q "https://huggingface.co/LiquidAI/LFM2-350M-GGUF/resolve/main/LFM2-350M-Q4_K_M.gguf" || fail "missing LFM2-350M Hugging Face URL"
if echo "$worker" | grep -q '"/models/'; then
	fail "worker still references local /models/ path"
fi
pass "Worker uses direct Hugging Face links"

# 7. Same-origin model cache allowlist and status endpoint
echo -n "7. Same-origin model cache allowlist & status... "
code=$(curl -sw "%{http_code}" -o /dev/null "$BASE/vendor/auren/models/not-allowlisted.gguf?status=1")
[ "$code" = "404" ] || fail "expected 404 for unknown model, got $code"
st=$(curl -s "$BASE/vendor/auren/models/LFM2-VL-450M-Q4_0.gguf?status=1")
echo "$st" | grep -q '"ready":' || fail "missing ready field in model status JSON: $st"
echo "$st" | grep -q '"state":' || fail "missing state field in model status JSON: $st"
st2=$(curl -s "$BASE/vendor/auren/models/Qwen3VL-2B-Instruct-Q4_K_M.gguf?status=1")
echo "$st2" | grep -q '"ready":' || fail "missing ready field in Qwen3-VL-2B status JSON: $st2"
st3=$(curl -s "$BASE/vendor/auren/models/Escriba-OCR-1B-Q4_K_M.gguf?status=1")
echo "$st3" | grep -q '"ready":' || fail "missing ready field in Escriba-OCR-1B status JSON: $st3"
pass "Same-origin model cache allowlist and status JSON verified"

echo "=== All mods/chat tests PASS ==="
