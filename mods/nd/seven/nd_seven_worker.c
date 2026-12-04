/*
 * nd_seven_worker.c — Lightweight WASM compute worker entry point
 * compiled into htdocs/nd_worker.wasm (~200 KB, <2 MB initial linear memory).
 *
 * Exports only the generic libstele compute worker ABI:
 *   - stl_job_alloc(size) -> ptr
 *   - stl_job_free(ptr)
 *   - stl_job_exec(kind, in_ptr, in_len, out_ptr, out_cap) -> int32_t
 */

#include "nd_seven_jobs.h"
#include <ttypt/iso.h>
#include <stdlib.h>
#include <stdint.h>

ISO_EXPORT(void *, stl_job_alloc, uint32_t size)
{
	return malloc(size ? (size_t)size : 1u);
}

ISO_EXPORT(void, stl_job_free, void *ptr)
{
	free(ptr);
}

ISO_EXPORT(int32_t, stl_job_exec, uint32_t kind, const void *in_buf, uint32_t in_len,
           void *out_buf, uint32_t out_cap)
{
	return nd_seven_job_exec(kind, in_buf, in_len, out_buf, out_cap);
}
