// Host harness (see run.sh) around the REAL quickjs-ng engine, quickjs-api.c (napi) and jsr.cpp/jsr.h (NapiScope).
// Models: JS job (Svelte flush) -> native call (view removal) -> Java listener -> JNI -> NapiScope -> JS callback.
#include "jsr.h"
#include <string>
#include <cstdio>
#include <vector>
namespace tns { bool LogEnabled = false; }

static napi_env env;
static napi_value HostCall(napi_env e, napi_callback_info info) {
    // What Java_com_tns_Runtime_callJSMethodNative does: open a NapiScope, call the JS callback.
    size_t argc = 1; napi_value arg;
    napi_get_cb_info(e, info, &argc, &arg, nullptr, nullptr);
    NapiScope scope(e);
    napi_value g; napi_get_global(e, &g);
    napi_value r;
    napi_call_function(e, g, arg, 0, nullptr, &r);
    return nullptr;
}
static napi_value DrainNow(napi_env e, napi_callback_info) {  // __drainMicrotaskQueue
    js_execute_pending_jobs(e);
    return nullptr;
}
static void run(const char* src) {
    napi_handle_scope hs; napi_open_handle_scope(env, &hs);
    napi_value s, r;
    napi_create_string_utf8(env, src, NAPI_AUTO_LENGTH, &s);
    if (js_execute_script(env, s, "test.js", &r) != napi_ok) printf("script error\n");
    napi_close_handle_scope(env, hs);
}
static std::string getLog() {
    napi_handle_scope hs; napi_open_handle_scope(env, &hs);
    napi_value s; napi_create_string_utf8(env, "log.join(' > ')", NAPI_AUTO_LENGTH, &s);
    napi_value r; js_execute_script(env, s, "log.js", &r);
    char buf[512]; size_t n; napi_get_value_string_utf8(env, r, buf, sizeof buf, &n);
    napi_close_handle_scope(env, hs);
    return std::string(buf, n);
}
static int failures = 0;
static void check(const char* name, const std::string& got, const std::string& want) {
    bool ok = got == want;
    printf("%s %s\n   got : %s\n   want: %s\n", ok ? "PASS" : "FAIL", name, got.c_str(), want.c_str());
    if (!ok) failures++;
}
static const char* PRELUDE = "globalThis.log=[]; async function work(){ await null; log.push('continuation'); }";
static const char* FLUSH_JOB =
    "Promise.resolve().then(()=>{ log.push('flush:start'); work(); hostCall(()=>log.push('java listener')); log.push('flush:end'); });";

int main() {
    jsr_ns_runtime rt; js_create_runtime(&rt); js_create_napi_env(&env, rt);
    napi_handle_scope top; napi_open_handle_scope(env, &top);
    napi_value g; napi_get_global(env, &g);
    napi_value f;
    napi_create_function(env, "hostCall", NAPI_AUTO_LENGTH, HostCall, nullptr, &f); napi_set_named_property(env, g, "hostCall", f);
    napi_create_function(env, "drainNow", NAPI_AUTO_LENGTH, DrainNow, nullptr, &f); napi_set_named_property(env, g, "drainNow", f);
    const std::string want = "flush:start > java listener > flush:end > continuation";

    { // 1: outermost entry is a NapiScope (JNI entry / timer / frame callback): jobs drain when it unwinds.
        run(PRELUDE);
        { NapiScope scope(env); run(FLUSH_JOB); }
        check("job -> native -> JS callback, drain at NapiScope exit", getLog(), want);
    }
    { // 2: drain started with no scope (MessageLoopTimer::PumpMessageLoopCallback calls js_execute_pending_jobs directly).
        run("log.length=0;");
        run(FLUSH_JOB);
        js_execute_pending_jobs(env);
        check("job -> native -> JS callback, drain from message loop pump", getLog(), want);
    }
    { // 3: a native call inside the job asks for an explicit drain (__drainMicrotaskQueue): must not re-enter.
        run("log.length=0;");
        run("Promise.resolve().then(()=>{ log.push('flush:start'); work(); drainNow(); log.push('flush:end'); });");
        js_execute_pending_jobs(env);
        check("explicit drain from inside a job is not re-entrant", getLog(), want.substr(0,0) + "flush:start > flush:end > continuation");
    }
    { // 4: jobs queued while draining still run (outermost loop keeps going), in order.
        run("log.length=0;");
        run("Promise.resolve().then(()=>{ log.push('a'); hostCall(()=>Promise.resolve().then(()=>log.push('queued by callback'))); log.push('b'); });");
        js_execute_pending_jobs(env);
        check("jobs queued by a nested callback run after the current job", getLog(), "a > b > queued by callback");
    }
    printf("%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
