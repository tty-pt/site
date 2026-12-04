#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include <ttypt/xy-mod.h>
#include <ttypt/axil.h>

#include "../common/common.h"
#include "chat-types.h"
#include "ux/chat_ui.h"

/* ── Same-Origin GGUF Model Cache (var/models/) ──────────────────
 * Serves allowlisted Hugging Face GGUF weights from same-origin
 * /vendor/auren/models/:name so browsers running strict third-party
 * blockers (e.g. NoScript) never have to fetch huggingface.co or
 * *.hf.co directly. Downloads run off the event loop in a detached
 * worker thread and publish atomically via rename(.part -> final). */

#define MODEL_CACHE_DIR "var/models"

typedef enum {
	MODEL_DL_IDLE = 0,
	MODEL_DL_RUNNING = 1,
	MODEL_DL_READY = 2,
	MODEL_DL_FAILED = 3
} model_dl_state_t;

typedef struct {
	const char *filename;
	const char *hf_url;
	uint64_t expected_size;
	model_dl_state_t state;
	uint64_t total_bytes;
	char error[128];
} auren_model_slot_t;

static pthread_mutex_t g_models_mu = PTHREAD_MUTEX_INITIALIZER;

static auren_model_slot_t g_models[] = {
	{
		"LFM2-350M-Q4_K_M.gguf",
		"https://huggingface.co/LiquidAI/LFM2-350M-GGUF/resolve/main/LFM2-350M-Q4_K_M.gguf",
		229300000ULL, MODEL_DL_IDLE, 0, ""
	},
	{
		"LFM2-700M-Q4_K_M.gguf",
		"https://huggingface.co/LiquidAI/LFM2-700M-GGUF/resolve/main/LFM2-700M-Q4_K_M.gguf",
		469000000ULL, MODEL_DL_IDLE, 0, ""
	},
	{
		"qwen2.5-0.5b-instruct-q4_k_m.gguf",
		"https://huggingface.co/Qwen/Qwen2.5-0.5B-Instruct-GGUF/resolve/main/qwen2.5-0.5b-instruct-q4_k_m.gguf",
		491000000ULL, MODEL_DL_IDLE, 0, ""
	},
	{
		"SmolLM2-360M-Instruct-Q4_K_M.gguf",
		"https://huggingface.co/bartowski/SmolLM2-360M-Instruct-GGUF/resolve/main/SmolLM2-360M-Instruct-Q4_K_M.gguf",
		271000000ULL, MODEL_DL_IDLE, 0, ""
	},
	{
		"LFM2-VL-450M-Q4_0.gguf",
		"https://huggingface.co/LiquidAI/LFM2-VL-450M-GGUF/resolve/main/LFM2-VL-450M-Q4_0.gguf",
		219307424ULL, MODEL_DL_IDLE, 0, ""
	},
	{
		"mmproj-LFM2-VL-450M-Q8_0.gguf",
		"https://huggingface.co/LiquidAI/LFM2-VL-450M-GGUF/resolve/main/mmproj-LFM2-VL-450M-Q8_0.gguf",
		103890016ULL, MODEL_DL_IDLE, 0, ""
	},
	{
		"SmolVLM-256M-Instruct-Q8_0.gguf",
		"https://huggingface.co/ggml-org/SmolVLM-256M-Instruct-GGUF/resolve/main/SmolVLM-256M-Instruct-Q8_0.gguf",
		175054528ULL, MODEL_DL_IDLE, 0, ""
	},
	{
		"mmproj-SmolVLM-256M-Instruct-Q8_0.gguf",
		"https://huggingface.co/ggml-org/SmolVLM-256M-Instruct-GGUF/resolve/main/mmproj-SmolVLM-256M-Instruct-Q8_0.gguf",
		103769856ULL, MODEL_DL_IDLE, 0, ""
	},
	{
		"SmolVLM-500M-Instruct-Q8_0.gguf",
		"https://huggingface.co/ggml-org/SmolVLM-500M-Instruct-GGUF/resolve/main/SmolVLM-500M-Instruct-Q8_0.gguf",
		436800000ULL, MODEL_DL_IDLE, 0, ""
	},
	{
		"mmproj-SmolVLM-500M-Instruct-Q8_0.gguf",
		"https://huggingface.co/ggml-org/SmolVLM-500M-Instruct-GGUF/resolve/main/mmproj-SmolVLM-500M-Instruct-Q8_0.gguf",
		105000000ULL, MODEL_DL_IDLE, 0, ""
	},
	{
		"LFM2.5-VL-1.6B-Q4_K_M.gguf",
		"https://huggingface.co/LiquidAI/LFM2.5-VL-1.6B-GGUF/resolve/main/LFM2.5-VL-1.6B-Q4_K_M.gguf",
		731000000ULL, MODEL_DL_IDLE, 0, ""
	},
	{
		"mmproj-LFM2.5-VL-1.6b-Q8_0.gguf",
		"https://huggingface.co/LiquidAI/LFM2.5-VL-1.6B-GGUF/resolve/main/mmproj-LFM2.5-VL-1.6b-Q8_0.gguf",
		428000000ULL, MODEL_DL_IDLE, 0, ""
	},
	{
		"Qwen3VL-2B-Instruct-Q4_K_M.gguf",
		"https://huggingface.co/Qwen/Qwen3-VL-2B-Instruct-GGUF/resolve/main/Qwen3VL-2B-Instruct-Q4_K_M.gguf",
		1107400000ULL, MODEL_DL_IDLE, 0, ""
	},
	{
		"mmproj-Qwen3VL-2B-Instruct-Q8_0.gguf",
		"https://huggingface.co/Qwen/Qwen3-VL-2B-Instruct-GGUF/resolve/main/mmproj-Qwen3VL-2B-Instruct-Q8_0.gguf",
		445000000ULL, MODEL_DL_IDLE, 0, ""
	},
	{
		"Escriba-OCR-1B-Q4_K_M.gguf",
		"https://huggingface.co/tardellirs/Escriba-OCR-1B-GGUF/resolve/main/Escriba-OCR-1B-Q4_K_M.gguf",
		396701760ULL, MODEL_DL_IDLE, 0, ""
	},
	{
		"mmproj-Escriba-OCR-1B-Q8_0.gguf",
		"https://huggingface.co/tardellirs/Escriba-OCR-1B-GGUF/resolve/main/mmproj-Escriba-OCR-1B-Q8_0.gguf",
		449452640ULL, MODEL_DL_IDLE, 0, ""
	},
};

#define MODEL_SLOT_COUNT (sizeof(g_models) / sizeof(g_models[0]))

static auren_model_slot_t *find_model_slot(const char *name)
{
	if (!name || !name[0])
		return NULL;
	for (size_t i = 0; i < MODEL_SLOT_COUNT; i++) {
		if (strcmp(g_models[i].filename, name) == 0)
			return &g_models[i];
	}
	return NULL;
}

static void model_paths(const char *filename, char *final_path, size_t final_sz,
                        char *part_path, size_t part_sz)
{
	snprintf(final_path, final_sz, "%s/%s", MODEL_CACHE_DIR, filename);
	if (part_path && part_sz > 0)
		snprintf(part_path, part_sz, "%s/%s.part", MODEL_CACHE_DIR, filename);
}

static void ensure_model_cache_dir(void)
{
	(void)mkdir("var", 0755);
	(void)mkdir(MODEL_CACHE_DIR, 0755);
}

static void *model_download_thread(void *arg)
{
	auren_model_slot_t *slot = (auren_model_slot_t *)arg;
	char final_path[512];
	char part_path[512];
	model_paths(slot->filename, final_path, sizeof(final_path),
	            part_path, sizeof(part_path));

	ensure_model_cache_dir();
	unlink(part_path);

	pid_t pid = fork();
	if (pid == 0) {
		int devnull = open("/dev/null", O_RDWR);
		if (devnull >= 0) {
			dup2(devnull, STDIN_FILENO);
			dup2(devnull, STDOUT_FILENO);
			dup2(devnull, STDERR_FILENO);
			if (devnull > STDERR_FILENO)
				close(devnull);
		}
		char *argv[] = {
			"curl", "-fsSL",
			"--retry", "2",
			"--retry-delay", "1",
			"--connect-timeout", "15",
			"-o", part_path,
			(char *)slot->hf_url,
			NULL
		};
		execvp("curl", argv);
		_exit(127);
	}

	int ok = 0;
	char errbuf[128] = {0};
	uint64_t final_size = 0;

	if (pid < 0) {
		snprintf(errbuf, sizeof(errbuf), "fork failed: %s", strerror(errno));
	} else {
		int status = 0;
		pid_t w;
		do {
			w = waitpid(pid, &status, 0);
		} while (w < 0 && errno == EINTR);

		if (w < 0) {
			snprintf(errbuf, sizeof(errbuf), "waitpid failed: %s", strerror(errno));
		} else if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
			snprintf(errbuf, sizeof(errbuf), "upstream fetch failed (curl exit %d)",
			         WIFEXITED(status) ? WEXITSTATUS(status) : -1);
		} else {
			struct stat st;
			if (stat(part_path, &st) != 0 || st.st_size <= 0) {
				snprintf(errbuf, sizeof(errbuf), "downloaded file is empty");
			} else if (rename(part_path, final_path) != 0) {
				snprintf(errbuf, sizeof(errbuf), "cache publish failed: %s",
				         strerror(errno));
			} else {
				final_size = (uint64_t)st.st_size;
				ok = 1;
			}
		}
	}

	if (!ok)
		unlink(part_path);

	pthread_mutex_lock(&g_models_mu);
	if (ok) {
		slot->state = MODEL_DL_READY;
		slot->total_bytes = final_size;
		slot->error[0] = '\0';
	} else {
		slot->state = MODEL_DL_FAILED;
		snprintf(slot->error, sizeof(slot->error), "%s", errbuf);
	}
	pthread_mutex_unlock(&g_models_mu);
	return NULL;
}

static void start_model_download_locked(auren_model_slot_t *slot)
{
	if (slot->state == MODEL_DL_RUNNING)
		return;
	slot->state = MODEL_DL_RUNNING;
	slot->total_bytes = slot->expected_size;
	slot->error[0] = '\0';

	pthread_attr_t attr;
	pthread_t tid;
	pthread_attr_init(&attr);
	pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
	if (pthread_create(&tid, &attr, model_download_thread, slot) != 0) {
		slot->state = MODEL_DL_FAILED;
		snprintf(slot->error, sizeof(slot->error), "pthread_create failed");
	}
	pthread_attr_destroy(&attr);
}

static int chat_model_handler(int fd, char *body)
{
	(void)body;
	char name[160] = {0};
	if (axil_env_get(fd, name, sizeof(name), "PATTERN_PARAM_NAME") != 0 || !name[0]) {
		axil_respond_plain(fd, 404, "Not Found");
		return 0;
	}

	auren_model_slot_t *slot = find_model_slot(name);
	if (!slot) {
		axil_respond_plain(fd, 404, "Unknown model");
		return 0;
	}

	char final_path[512];
	char part_path[512];
	model_paths(slot->filename, final_path, sizeof(final_path),
	            part_path, sizeof(part_path));

	char qs[256] = {0};
	axil_env_get(fd, qs, sizeof(qs), "QUERY_STRING");
	int want_prepare = (strstr(qs, "prepare=1") != NULL);
	int want_status = want_prepare || (strstr(qs, "status=1") != NULL);

	struct stat st;
	if (stat(final_path, &st) == 0 && st.st_size > 0) {
		pthread_mutex_lock(&g_models_mu);
		slot->state = MODEL_DL_READY;
		slot->total_bytes = (uint64_t)st.st_size;
		slot->error[0] = '\0';
		pthread_mutex_unlock(&g_models_mu);

		if (want_status) {
			char json[256];
			snprintf(json, sizeof(json),
			         "{\"ready\":true,\"state\":\"ready\",\"size\":%llu,\"loaded\":%llu,\"total\":%llu}",
			         (unsigned long long)st.st_size,
			         (unsigned long long)st.st_size,
			         (unsigned long long)st.st_size);
			axil_respond_json(fd, 200, json);
			return 0;
		}

		char etag[64];
		snprintf(etag, sizeof(etag), "\"%llu-%llu\"",
		         (unsigned long long)st.st_size,
		         (unsigned long long)st.st_mtime);
		axil_header_set(fd, "ETag", etag);
		axil_header_set(fd, "Cache-Control", "public, max-age=31536000, immutable");
		axil_sendfile(fd, final_path);
		return 0;
	}

	/* File is not yet cached on disk */
	model_dl_state_t state;
	uint64_t total_bytes;
	char errbuf[128];

	pthread_mutex_lock(&g_models_mu);
	if (want_prepare || !want_status) {
		if (slot->state == MODEL_DL_IDLE || slot->state == MODEL_DL_FAILED)
			start_model_download_locked(slot);
	}
	state = slot->state;
	total_bytes = slot->total_bytes ? slot->total_bytes : slot->expected_size;
	snprintf(errbuf, sizeof(errbuf), "%s", slot->error);
	pthread_mutex_unlock(&g_models_mu);

	uint64_t loaded_bytes = 0;
	struct stat pst;
	if (state == MODEL_DL_RUNNING && stat(part_path, &pst) == 0 && pst.st_size > 0) {
		loaded_bytes = (uint64_t)pst.st_size;
		if (loaded_bytes > total_bytes)
			total_bytes = loaded_bytes;
	}

	const char *state_str = "idle";
	if (state == MODEL_DL_RUNNING)
		state_str = "downloading";
	else if (state == MODEL_DL_READY)
		state_str = "ready";
	else if (state == MODEL_DL_FAILED)
		state_str = "failed";

	char json[512];
	snprintf(json, sizeof(json),
	         "{\"ready\":false,\"state\":\"%s\",\"loaded\":%llu,\"total\":%llu,\"error\":\"%s\"}",
	         state_str,
	         (unsigned long long)loaded_bytes,
	         (unsigned long long)total_bytes,
	         errbuf);

	if (want_status) {
		axil_respond_json(fd, 200, json);
	} else {
		axil_header_set(fd, "Retry-After", "2");
		axil_respond_json(fd, 503, json);
	}
	return 0;
}

static int render_chat_page(int fd, const chat_state_t *st)
{
	char user[ENV_VALUE_LEN] = {0};
	axil_env_get(fd, user, sizeof(user), "REMOTE_USER");

	bud_node *chat_view = chat_ui_render_view(st);

	char extra_head[1024];
	snprintf(extra_head, sizeof(extra_head),
	         "<link rel=\"stylesheet\" href=\"/chat.css?v=2\">\n"
	         "<script type=\"module\" src=\"/chat-client.js?v=3\"></script>\n");

	respond_allow_connect_src(fd, "https://huggingface.co https://*.hf.co");
	return site_ui_respond_page(
	        fd, "Chat", "/chat", "🧠", user, extra_head, "chat", chat_view);
}

static int chat_route_handler(int fd, char *body)
{
	(void)body;
	char uri[1024] = {0};
	char method[32] = {0};
	axil_env_get(fd, uri, sizeof(uri), "DOCUMENT_URI");
	axil_env_get(fd, method, sizeof(method), "REQUEST_METHOD");

	char *q = strchr(uri, '?');
	if (q) *q = '\0';

	if (strcmp(uri, "/chat/") == 0) {
		axil_header_set(fd, "Location", "/chat");
		axil_respond(fd, 301, "");
		return 0;
	}

	chat_state_t st;
	memset(&st, 0, sizeof(st));
	snprintf(st.model, sizeof(st.model), "lfm2-350m");
	snprintf(st.status, sizeof(st.status), "loading");
	st.webgpu_available = 0;
	st.cached = 0;
	st.percent = 0;
	st.streaming = 0;
	st.msg_count = 0;

	return render_chat_page(fd, &st);
}

XY_MODULE_API void xy_install(void)
{
	xy_load("./mods/common/common");
	axil_register_handler("/chat", chat_route_handler);
	axil_register_handler("/chat/", chat_route_handler);
	axil_register_handler("GET:/vendor/auren/models/:name", chat_model_handler);
}
