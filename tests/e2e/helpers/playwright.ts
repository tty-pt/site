// Thin Playwright shim for Deno E2E tests: falls back to system Chrome/Chromium
// only when Playwright's bundled browser binary has not been downloaded.
import * as pw from "npm:playwright@1.60.0";

export * from "npm:playwright@1.60.0";

function findSystemChrome(): string | undefined {
  const envPath = Deno.env.get("PLAYWRIGHT_CHROMIUM_EXECUTABLE_PATH");
  if (envPath) {
    try {
      Deno.statSync(envPath);
      return envPath;
    } catch { /* fall through */ }
  }
  const candidates = [
    "/usr/bin/google-chrome",
    "/usr/bin/chromium-browser",
    "/usr/bin/chromium",
    "/snap/bin/chromium",
  ];
  for (const p of candidates) {
    try {
      Deno.statSync(p);
      return p;
    } catch { /* try next */ }
  }
  return undefined;
}

function defaultExecutablePath(): string | undefined {
  const bundled = pw.chromium.executablePath();
  try {
    Deno.statSync(bundled);
    return undefined;
  } catch {
    return findSystemChrome();
  }
}

const origLaunch = pw.chromium.launch.bind(pw.chromium);
const origLaunchPersistent = pw.chromium.launchPersistentContext.bind(pw.chromium);

export const chromium: typeof pw.chromium = new Proxy(pw.chromium, {
  get(target, prop, receiver) {
    if (prop === "launch") {
      return (options?: Parameters<typeof pw.chromium.launch>[0]) => {
        if (options?.executablePath || options?.channel) {
          return origLaunch(options);
        }
        const sys = defaultExecutablePath();
        return origLaunch(sys ? { ...options, executablePath: sys } : options);
      };
    }
    if (prop === "launchPersistentContext") {
      return (
        userDataDir: string,
        options?: Parameters<typeof pw.chromium.launchPersistentContext>[1],
      ) => {
        if (options?.executablePath || options?.channel) {
          return origLaunchPersistent(userDataDir, options);
        }
        const sys = defaultExecutablePath();
        return origLaunchPersistent(
          userDataDir,
          sys ? { ...options, executablePath: sys } : options,
        );
      };
    }
    const val = Reflect.get(target, prop, receiver);
    return typeof val === "function" ? val.bind(target) : val;
  },
});

export default { ...pw, chromium };
